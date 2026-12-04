// Copyright 2026 Yin Yue (241220076). All rights reserved.
#include <string>

#include "se/services/trade_service.h"

#include "se/services/auth_service.h"

namespace se {
namespace {

constexpr Time kReceiptRemindAfter = 48 * kSecondsPerHour;
constexpr Time kHandoverAfter = 7 * kSecondsPerDay;

}  // namespace

Status TradeService::ConfirmDelivery(Id seller_id, Id trade_id,
                                     Time delivery_time,
                                     const std::string& place) {
  Result<Trade> tr = trades_->FindById(trade_id);
  if (!tr.ok()) return tr.status;
  Trade t = tr.value;
  if (t.seller_id != seller_id) {
    return Status::Fail(ErrorCode::kPermissionDenied,
                        "只有卖家可确认交付");
  }
  if (t.status != TradeStatus::kPendingDelivery) {
    return Status::Fail(ErrorCode::kStateInvalid,
                        "交易当前状态不可确认交付");
  }
  if (place.empty()) {
    return Status::Fail(ErrorCode::kInvalidInput, "交付地点必填");
  }
  const Time now = clock_->Now();
  t.delivery_time = delivery_time > 0 ? delivery_time : now;
  t.delivery_place = place;
  t.seller_confirmed_at = now;
  t.status = TradeStatus::kPendingReceipt;
  Status s = trades_->Update(t);
  if (!s.ok()) return s;
  notifications_->Send(
      t.buyer_id, "DELIVERY_CONFIRMED",
      "卖家已确认交付（交易#" + std::to_string(t.id) + "，地点：" +
          place + "），请收货后48小时内确认",
      "TRADE", t.id);
  audit_->LogUser(seller_id, "CONFIRM_DELIVERY", "TRADE", t.id,
                  OpResult::kSuccess, "地点:" + place);
  return Status::Ok();
}

Status TradeService::ConfirmReceipt(Id buyer_id, Id trade_id) {
  Result<Trade> tr = trades_->FindById(trade_id);
  if (!tr.ok()) return tr.status;
  Trade t = tr.value;
  if (t.buyer_id != buyer_id) {
    return Status::Fail(ErrorCode::kPermissionDenied,
                        "只有买家可确认收货");
  }
  if (t.status != TradeStatus::kPendingReceipt) {
    return Status::Fail(ErrorCode::kStateInvalid,
                        "交易当前状态不可确认收货（勿重复操作）");
  }
  const Time now = clock_->Now();
  Transaction tx(db_);
  if (!tx.active()) {
    return Status::Fail(ErrorCode::kInternal, "无法开启写事务");
  }
  t.status = TradeStatus::kCompleted;
  t.buyer_confirmed_at = now;
  Status s = trades_->Update(t);
  if (!s.ok()) return s;
  // 预约 CONFIRMED→COMPLETED（守卫更新，幂等）。
  Result<Reservation> rr = reservations_->FindById(t.reservation_id);
  if (rr.ok()) {
    Reservation r = rr.value;
    Status rs = reservations_->UpdateStatusGuarded(
        r.id, ReservationStatus::kConfirmed,
        ReservationStatus::kCompleted);
    if (rs.ok()) {
      r.status = ReservationStatus::kCompleted;
      reservations_->Update(r);
    }
  }
  // 商品 RESERVED→SOLD（状态机+乐观锁）。
  Result<Product> pr = products_->FindById(t.product_id);
  if (pr.ok()) {
    Product p = pr.value;
    ProductStatus to = p.status;
    Status ps = product_state_machine_.Transition(
        p.status, ProductEvent::kComplete, &to);
    if (ps.ok()) {
      products_->UpdateStatusGuarded(p.id, p.status, to, p.version,
                                     p.version + 1, now);
    }
  }
  s = tx.Commit();
  if (!s.ok()) return s;
  notifications_->Send(t.seller_id, "TRADE_COMPLETED",
                       "买家已确认收货，交易#" + std::to_string(t.id) +
                           "完成",
                       "TRADE", t.id);
  audit_->LogUser(buyer_id, "CONFIRM_RECEIPT", "TRADE", t.id,
                  OpResult::kSuccess, "");
  return Status::Ok();
}

Result<Id> TradeService::RaiseDispute(Id actor_id, Id trade_id,
                                      const std::string& reason) {
  Result<Trade> tr = trades_->FindById(trade_id);
  if (!tr.ok()) return Result<Id>::Fail(tr.status.code, tr.status.message);
  Trade t = tr.value;
  if (t.buyer_id != actor_id && t.seller_id != actor_id) {
    return Result<Id>::Fail(ErrorCode::kPermissionDenied,
                            "只有交易双方可发起纠纷");
  }
  if (t.status != TradeStatus::kPendingDelivery &&
      t.status != TradeStatus::kPendingReceipt) {
    return Result<Id>::Fail(ErrorCode::kStateInvalid,
                            "当前状态不可发起纠纷");
  }
  if (reason.empty()) {
    return Result<Id>::Fail(ErrorCode::kInvalidInput, "纠纷原因必填");
  }
  Result<bool> open = reports_->HasOpenTradeReport(t.id);
  if (open.ok() && open.value) {
    return Result<Id>::Fail(ErrorCode::kDuplicate,
                            "该交易已有未结纠纷，请勿重复申请");
  }
  Report report;
  report.reporter_id = actor_id;
  report.target_type = TargetType::kTrade;
  report.target_id = t.id;
  report.reason = reason;
  report.status = ReportStatus::kPending;
  report.created_at = clock_->Now();
  Result<Id> rid = reports_->Insert(report);
  if (!rid.ok()) return rid;
  t.status = TradeStatus::kDisputed;
  Status s = trades_->Update(t);
  if (!s.ok()) return Result<Id>::Fail(s.code, s.message);
  const Id other =
      actor_id == t.buyer_id ? t.seller_id : t.buyer_id;
  notifications_->Send(other, "DISPUTE_RAISED",
                       "交易#" + std::to_string(t.id) +
                           "被对方申请纠纷处理：" + reason,
                       "TRADE", t.id);
  audit_->LogUser(actor_id, "RAISE_DISPUTE", "TRADE", t.id,
                  OpResult::kSuccess, "举报#" + std::to_string(rid.value));
  return rid;
}

Status TradeService::UploadEvidence(Id actor_id, Id trade_id,
                                    const std::string& file_url,
                                    const std::string& description) {
  Result<Trade> tr = trades_->FindById(trade_id);
  if (!tr.ok()) return tr.status;
  const Trade& t = tr.value;
  if (t.buyer_id != actor_id && t.seller_id != actor_id) {
    return Status::Fail(ErrorCode::kPermissionDenied,
                        "只有交易双方可上传证据");
  }
  if (t.status != TradeStatus::kDisputed &&
      t.status != TradeStatus::kAdminReview) {
    return Status::Fail(ErrorCode::kStateInvalid,
                        "仅纠纷处理中的交易可上传证据");
  }
  if (file_url.empty()) {
    return Status::Fail(ErrorCode::kInvalidInput, "证据文件路径必填");
  }
  Evidence e;
  e.trade_id = trade_id;
  e.uploader_id = actor_id;
  e.file_url = file_url;  // 原型记录本地路径，不做真实文件存储
  e.description = description;
  e.uploaded_at = clock_->Now();
  Result<Id> id = evidence_->Insert(e);
  if (!id.ok()) return id.status;
  audit_->LogUser(actor_id, "UPLOAD_EVIDENCE", "TRADE", trade_id,
                  OpResult::kSuccess, file_url);
  return Status::Ok();
}

Status TradeService::AdminCloseTrade(Id admin_id, Id trade_id,
                                     bool complete,
                                     const std::string& reason) {
  Result<User> admin = users_->FindById(admin_id);
  if (!admin.ok()) return admin.status;
  Status perm = RequireAdminRole(admin.value);
  if (!perm.ok()) return perm;
  if (reason.empty()) {
    return Status::Fail(ErrorCode::kInvalidInput, "裁决说明必填");
  }
  Result<Trade> tr = trades_->FindById(trade_id);
  if (!tr.ok()) return tr.status;
  Trade t = tr.value;
  if (t.status != TradeStatus::kDisputed &&
      t.status != TradeStatus::kAdminReview) {
    return Status::Fail(ErrorCode::kStateInvalid,
                        "交易不在纠纷处理中");
  }
  const Time now = clock_->Now();
  Transaction tx(db_);
  if (!tx.active()) {
    return Status::Fail(ErrorCode::kInternal, "无法开启写事务");
  }
  if (complete) {
    t.status = TradeStatus::kCompleted;
    t.buyer_confirmed_at = now;  // 管理员代确认（线下已核实）
    Status s = trades_->Update(t);
    if (!s.ok()) return s;
    Result<Reservation> rr = reservations_->FindById(t.reservation_id);
    if (rr.ok()) {
      Reservation r = rr.value;
      Status rs = reservations_->UpdateStatusGuarded(
          r.id, ReservationStatus::kConfirmed,
          ReservationStatus::kCompleted);
      if (rs.ok()) {
        r.status = ReservationStatus::kCompleted;
        reservations_->Update(r);
      }
    }
    Result<Product> pr = products_->FindById(t.product_id);
    if (pr.ok()) {
      Product p = pr.value;
      ProductStatus to = p.status;
      Status ps = product_state_machine_.Transition(
          p.status, ProductEvent::kComplete, &to);
      if (ps.ok()) {
        products_->UpdateStatusGuarded(p.id, p.status, to, p.version,
                                       p.version + 1, now);
      }
    }
  } else {
    t.status = TradeStatus::kCancelled;
    Status s = trades_->Update(t);
    if (!s.ok()) return s;
    Result<Reservation> rr = reservations_->FindById(t.reservation_id);
    if (rr.ok()) {
      Reservation r = rr.value;
      Status rs = reservations_->UpdateStatusGuarded(
          r.id, ReservationStatus::kConfirmed,
          ReservationStatus::kCancelled);
      if (rs.ok()) {
        r.status = ReservationStatus::kCancelled;
        r.cancel_reason = "管理员裁决取消：" + reason;
        r.cancel_by = CancelBy::kSystem;
        r.cancelled_at = now;
        reservations_->Update(r);
      }
    }
    Result<Product> pr = products_->FindById(t.product_id);
    if (pr.ok()) {
      Product p = pr.value;
      ProductStatus to = p.status;
      Status ps = product_state_machine_.Transition(
          p.status, ProductEvent::kCancelDeal, &to);
      if (ps.ok()) {
        products_->UpdateStatusGuarded(p.id, p.status, to, p.version,
                                       p.version + 1, now);
      }
    }
  }
  Status s = tx.Commit();
  if (!s.ok()) return s;
  const std::string verdict = complete ? "裁决完成交易" : "裁决取消交易";
  notifications_->Send(t.buyer_id, "DISPUTE_RESOLVED",
                       "交易#" + std::to_string(t.id) + verdict + "：" +
                           reason,
                       "TRADE", t.id);
  notifications_->Send(t.seller_id, "DISPUTE_RESOLVED",
                       "交易#" + std::to_string(t.id) + verdict + "：" +
                           reason,
                       "TRADE", t.id);
  audit_->LogUser(admin_id, "CLOSE_DISPUTE", "TRADE", t.id,
                  OpResult::kSuccess, verdict + ":" + reason);
  return Status::Ok();
}

Result<int> TradeService::RemindUnreceived() {
  const Time now = clock_->Now();
  Result<std::vector<Trade>> list =
      trades_->FindUnremindedOlderThan(now - kReceiptRemindAfter);
  if (!list.ok()) return Result<int>::Fail(list.status.code,
                                           list.status.message);
  int reminded = 0;
  for (Trade t : list.value) {
    notifications_->Send(
        t.buyer_id, "RECEIPT_REMIND",
        "交易#" + std::to_string(t.id) +
            "卖家确认交付已超48小时，请尽快确认收货（7天未确认将移交管理员）",
        "TRADE", t.id);
    t.receipt_reminded_at = now;
    trades_->Update(t);
    audit_->LogSystem("REMIND_RECEIPT", "TRADE", t.id,
                      OpResult::kSuccess, "48h提醒");
    reminded += 1;
  }
  return Result<int>::Ok(reminded);
}

Result<int> TradeService::HandoverToAdmin() {
  const Time now = clock_->Now();
  Result<std::vector<Trade>> list =
      trades_->FindUnreceivedOlderThan(now - kHandoverAfter);
  if (!list.ok()) return Result<int>::Fail(list.status.code,
                                           list.status.message);
  int handed = 0;
  for (Trade t : list.value) {
    // 幂等：已有未结纠纷（含买家主动发起）则只改状态不重复建单。
    Result<bool> open = reports_->HasOpenTradeReport(t.id);
    if (!open.ok()) continue;
    if (!open.value) {
      Report report;
      report.reporter_id = 0;  // 系统移交
      report.target_type = TargetType::kTrade;
      report.target_id = t.id;
      report.reason = "卖家确认交付后7天买家未确认收货，系统自动移交";
      report.status = ReportStatus::kPending;
      report.created_at = now;
      Result<Id> rid = reports_->Insert(report);
      if (!rid.ok()) continue;
    }
    t.status = TradeStatus::kAdminReview;
    Status s = trades_->Update(t);
    if (!s.ok()) continue;
    notifications_->Send(t.buyer_id, "TRADE_HANDOVER",
                         "交易#" + std::to_string(t.id) +
                             "超7天未确认收货，已移交管理员处理",
                         "TRADE", t.id);
    notifications_->Send(t.seller_id, "TRADE_HANDOVER",
                         "交易#" + std::to_string(t.id) +
                             "超7天未确认收货，已移交管理员处理",
                         "TRADE", t.id);
    audit_->LogSystem("HANDOVER_ADMIN", "TRADE", t.id,
                      OpResult::kSuccess, "7天未收货");
    handed += 1;
  }
  return Result<int>::Ok(handed);
}

Result<std::vector<Trade>> TradeService::ListMine(Id actor_id) {
  return trades_->ListByUser(actor_id);
}

Result<std::vector<Trade>> TradeService::ListAll(Id admin_id) {
  Result<User> admin = users_->FindById(admin_id);
  if (!admin.ok()) {
    return Result<std::vector<Trade>>::Fail(admin.status.code,
                                            admin.status.message);
  }
  Status perm = RequireAdminRole(admin.value);
  if (!perm.ok()) {
    return Result<std::vector<Trade>>::Fail(perm.code, perm.message);
  }
  return trades_->ListAll();
}

Result<Trade> TradeService::GetForParty(Id actor_id, Id trade_id) {
  Result<User> actor = users_->FindById(actor_id);
  if (!actor.ok()) return Result<Trade>::Fail(actor.status.code,
                                              actor.status.message);
  Result<Trade> tr = trades_->FindById(trade_id);
  if (!tr.ok()) return tr;
  const Trade& t = tr.value;
  if (actor.value.role != Role::kAdmin && t.buyer_id != actor_id &&
      t.seller_id != actor_id) {
    return Result<Trade>::Fail(ErrorCode::kPermissionDenied,
                               "只能查看自己参与的交易");
  }
  return tr;
}

Result<std::vector<Evidence>> TradeService::ListEvidence(Id actor_id,
                                                         Id trade_id) {
  Result<Trade> t = GetForParty(actor_id, trade_id);
  if (!t.ok()) {
    return Result<std::vector<Evidence>>::Fail(t.status.code,
                                               t.status.message);
  }
  return evidence_->ListByTrade(trade_id);
}

}  // namespace se
