// Copyright 2026 Yin Yue (241220076). All rights reserved.
#include <string>

#include "se/services/reservation_service.h"

namespace se {
namespace {

constexpr Time kRemindAfter = 24 * kSecondsPerHour;
constexpr Time kExpireAfter = 72 * kSecondsPerHour;
constexpr Time kCancelWindow = 24 * kSecondsPerHour;
constexpr int kCancelLimit = 3;
constexpr Time kBlockDuration = 24 * kSecondsPerHour;

}  // namespace

Result<Id> ReservationService::Create(Id buyer_id, Id product_id,
                                      int expected_version) {
  const Time now = clock_->Now();
  Result<User> buyer = users_->FindById(buyer_id);
  if (!buyer.ok()) return Result<Id>::Fail(buyer.status.code,
                                           buyer.status.message);
  if (buyer.value.role == Role::kAdmin) {
    return Result<Id>::Fail(ErrorCode::kPermissionDenied,
                            "管理员不参与预约");
  }
  if (!buyer.value.CanReserve(now)) {
    audit_->LogUser(buyer_id, "CREATE_RESERVATION", "PRODUCT", product_id,
                    OpResult::kFailure, "预约权限受限");
    const std::string until =
        buyer.value.ban_permanent ? "永久"
                                  : FormatTime(
                                        buyer.value.reserve_blocked_until);
    return Result<Id>::Fail(ErrorCode::kBlocked,
                            "预约权限受限（至" + until + "）");
  }
  Result<Product> pr = products_->FindById(product_id);
  if (!pr.ok()) return Result<Id>::Fail(pr.status.code, pr.status.message);
  Product p = pr.value;
  if (p.seller_id == buyer_id) {
    return Result<Id>::Fail(ErrorCode::kInvalidInput,
                            "不能预约自己发布的商品");
  }
  if (p.status != ProductStatus::kOnSale) {
    return Result<Id>::Fail(ErrorCode::kStateInvalid,
                            "商品当前不可预约（非在售状态）");
  }
  // expected_version=0 表示不做版本校验（内部调用/测试）；
  // 非0时严格比对，旧页面提交被拒（REQ-007）。
  if (expected_version != 0 && p.version != expected_version) {
    audit_->LogUser(buyer_id, "CREATE_RESERVATION", "PRODUCT", product_id,
                    OpResult::kFailure, "版本过期");
    return Result<Id>::Fail(ErrorCode::kVersionStale,
                            "商品信息已更新，请刷新后重试");
  }
  Result<Reservation> dup =
      reservations_->FindActiveByBuyerAndProduct(buyer_id, product_id);
  if (dup.ok()) {
    return Result<Id>::Fail(ErrorCode::kDuplicate,
                            "您已预约该商品，请勿重复预约");
  }
  Reservation r;
  r.product_id = product_id;
  r.buyer_id = buyer_id;
  r.price_at_reservation = p.price;  // 价格快照（REQ-007）
  r.status = ReservationStatus::kPending;
  r.created_at = now;
  Result<Id> id = reservations_->Insert(r);
  if (!id.ok()) {
    // 部分唯一索引兜底：并发重复预约在库级被拒（REQ-019）。
    if (id.status.code == ErrorCode::kInternal) {
      return Result<Id>::Fail(ErrorCode::kDuplicate,
                              "您已预约该商品，请勿重复预约");
    }
    return id;
  }
  notifications_->Send(
      p.seller_id, "NEW_RESERVATION",
      "买家 " + buyer.value.username + " 预约了《" + p.title +
          "》，请及时确认（72小时未确认将自动失效）",
      "RESERVATION", id.value);
  audit_->LogUser(buyer_id, "CREATE_RESERVATION", "RESERVATION", id.value,
                  OpResult::kSuccess,
                  "商品#" + std::to_string(product_id));
  return id;
}

Status ReservationService::GuardTransition(Reservation* r,
                                           ReservationEvent event) {
  ReservationStatus to = r->status;
  Status s = state_machine_.Transition(r->status, event, &to);
  if (!s.ok()) return s;
  s = reservations_->UpdateStatusGuarded(r->id, r->status, to);
  if (!s.ok()) return s;
  r->status = to;
  return Status::Ok();
}

Status ReservationService::CheckCancelLimit(const User& buyer) {
  const Time now = clock_->Now();
  Result<int> count =
      reservations_->CountCancelsSince(buyer.id, now - kCancelWindow);
  if (!count.ok()) return count.status;
  if (count.value >= kCancelLimit) {
    User u = buyer;
    u.reserve_blocked_until = now + kBlockDuration;
    Status s = users_->Update(u);
    if (!s.ok()) return s;
    notifications_->Send(
        u.id, "RESERVE_BLOCKED",
        "滚动24小时内主动取消预约已达3次，预约权限暂停24小时（至" +
            FormatTime(u.reserve_blocked_until) + "）",
        "USER", u.id);
    audit_->LogSystem("RESERVE_BLOCK", "USER", u.id, OpResult::kSuccess,
                      "24h内取消" + std::to_string(count.value) + "次");
  }
  return Status::Ok();
}

Status ReservationService::Cancel(Id actor_id, Id reservation_id,
                                  const std::string& reason) {
  const Time now = clock_->Now();
  Result<Reservation> rr = reservations_->FindById(reservation_id);
  if (!rr.ok()) return rr.status;
  Reservation r = rr.value;
  Result<Product> pr = products_->FindById(r.product_id);
  if (!pr.ok()) return pr.status;
  const Product p = pr.value;
  const bool is_buyer = actor_id == r.buyer_id;
  const bool is_seller = actor_id == p.seller_id;
  if (!is_buyer && !is_seller) {
    return Status::Fail(ErrorCode::kPermissionDenied,
                        "只有预约双方可取消预约");
  }
  if (!r.IsActive()) {
    // 重复取消不重复计数（REQ-008），幂等拒绝。
    return Status::Fail(ErrorCode::kStateInvalid,
                        "预约已处理，请勿重复操作");
  }
  const bool was_confirmed = r.status == ReservationStatus::kConfirmed;
  if (is_buyer && was_confirmed && reason.empty()) {
    return Status::Fail(ErrorCode::kInvalidInput,
                        "确认后取消必须填写原因");
  }
  Status s = GuardTransition(&r, ReservationEvent::kCancel);
  if (!s.ok()) return s;
  r.cancel_reason =
      reason.empty() ? (is_buyer ? "买家主动取消" : "卖家取消") : reason;
  r.cancel_by = is_buyer ? CancelBy::kBuyer : CancelBy::kSeller;
  r.cancelled_at = now;
  s = reservations_->Update(r);
  if (!s.ok()) return s;

  if (was_confirmed) {
    // 已确认预约取消：交易进入终态，商品回到在售（设计假设②）。
    Result<Trade> tr = trades_->FindByReservationId(r.id);
    if (tr.ok() && tr.value.status != TradeStatus::kCompleted &&
        tr.value.status != TradeStatus::kCancelled) {
      Trade t = tr.value;
      t.status = TradeStatus::kCancelled;
      trades_->Update(t);
    }
    if (p.status == ProductStatus::kReserved) {
      ProductStatus to = p.status;
      Status ps = product_state_machine_.Transition(
          p.status, ProductEvent::kCancelDeal, &to);
      if (ps.ok()) {
        products_->UpdateStatusGuarded(p.id, p.status, to, p.version,
                                       p.version + 1, now);
      }
    }
  }
  const Id other = is_buyer ? p.seller_id : r.buyer_id;
  notifications_->Send(
      other, "RESERVATION_CANCELLED",
      std::string(is_buyer ? "买家" : "卖家") + "取消了预约（商品#" +
          std::to_string(p.id) + "）：" + r.cancel_reason,
      "RESERVATION", r.id);
  if (is_buyer) {
    CheckCancelLimit(users_->FindById(actor_id).value);
  }
  audit_->LogUser(actor_id, "CANCEL_RESERVATION", "RESERVATION", r.id,
                  OpResult::kSuccess,
                  std::string(is_seller && was_confirmed
                                  ? "卖家取消已确认预约（可触发监管处罚）"
                                  : "") +
                      r.cancel_reason);
  return Status::Ok();
}

Status ReservationService::ConfirmBySeller(Id seller_id,
                                           Id reservation_id) {
  const Time now = clock_->Now();
  Result<Reservation> rr = reservations_->FindById(reservation_id);
  if (!rr.ok()) return rr.status;
  Reservation r = rr.value;
  Result<Product> pr = products_->FindById(r.product_id);
  if (!pr.ok()) return pr.status;
  Product p = pr.value;
  if (p.seller_id != seller_id) {
    return Status::Fail(ErrorCode::kPermissionDenied,
                        "只有卖家可确认预约");
  }
  if (r.status != ReservationStatus::kPending) {
    return Status::Fail(ErrorCode::kStateInvalid,
                        "预约已处理，请勿重复操作");
  }
  // 写事务：拿写锁后重读，防两个确认请求互踩（REQ-019）。
  Transaction tx(db_);
  if (!tx.active()) {
    return Status::Fail(ErrorCode::kInternal, "无法开启写事务");
  }
  Result<Product> pr2 = products_->FindById(p.id);
  if (!pr2.ok()) return pr2.status;
  p = pr2.value;
  if (p.status != ProductStatus::kOnSale) {
    return Status::Fail(ErrorCode::kConflict,
                        "商品已被其他请求处理，请刷新");
  }
  ProductStatus to = p.status;
  Status s = product_state_machine_.Transition(p.status,
                                               ProductEvent::kConfirm, &to);
  if (!s.ok()) return s;
  s = products_->UpdateStatusGuarded(p.id, p.status, to, p.version,
                                     p.version + 1, now);
  if (!s.ok()) return s;
  s = GuardTransition(&r, ReservationEvent::kConfirm);
  if (!s.ok()) return s;
  r.confirmed_at = now;
  s = reservations_->Update(r);
  if (!s.ok()) return s;
  // 生成交易（reservation_id 唯一约束保证一对一）。
  Trade t;
  t.reservation_id = r.id;
  t.product_id = p.id;
  t.buyer_id = r.buyer_id;
  t.seller_id = seller_id;
  t.status = TradeStatus::kPendingDelivery;
  Result<Id> tid = trades_->Insert(t);
  if (!tid.ok()) return tid.status;
  // 其余 PENDING 立即失效并通知（无缓冲期，REQ-009）。
  Result<std::vector<Reservation>> others =
      reservations_->ListByProduct(p.id);
  if (others.ok()) {
    for (Reservation o : others.value) {
      if (o.id == r.id || o.status != ReservationStatus::kPending) {
        continue;
      }
      Status os = GuardTransition(&o, ReservationEvent::kInvalidate);
      if (!os.ok()) continue;
      o.cancelled_at = now;
      o.cancel_by = CancelBy::kSystem;
      o.cancel_reason = "卖家已确认其他买家";
      reservations_->Update(o);
      notifications_->Send(
          o.buyer_id, "RESERVATION_INVALIDATED",
          "您预约的《" + p.title + "》已被卖家确认给其他买家，预约失效",
          "PRODUCT", p.id);
    }
  }
  s = tx.Commit();
  if (!s.ok()) return s;
  notifications_->Send(
      r.buyer_id, "RESERVATION_CONFIRMED",
      "卖家已确认您对《" + p.title + "》的预约，请线下联系交付（交易#" +
          std::to_string(tid.value) + "）",
      "TRADE", tid.value);
  audit_->LogUser(seller_id, "CONFIRM_RESERVATION", "RESERVATION", r.id,
                  OpResult::kSuccess,
                  "交易#" + std::to_string(tid.value));
  return Status::Ok();
}

Result<int> ReservationService::ExpireTimeoutReservations() {
  const Time now = clock_->Now();
  Result<std::vector<Reservation>> list =
      reservations_->FindPendingOlderThan(now - kExpireAfter);
  if (!list.ok()) return Result<int>::Fail(list.status.code,
                                           list.status.message);
  int expired = 0;
  for (Reservation r : list.value) {
    // 状态机+守卫更新保证幂等：已确认/取消的预约不会被误失效。
    Status s = GuardTransition(&r, ReservationEvent::kExpire);
    if (!s.ok()) continue;
    r.cancelled_at = now;
    r.cancel_by = CancelBy::kSystem;
    r.cancel_reason = "72小时未获卖家确认，自动失效";
    reservations_->Update(r);
    notifications_->Send(r.buyer_id, "RESERVATION_EXPIRED",
                         "您的预约（商品#" +
                             std::to_string(r.product_id) +
                             "）超过72小时未确认，已自动失效",
                         "RESERVATION", r.id);
    audit_->LogSystem("EXPIRE_RESERVATION", "RESERVATION", r.id,
                      OpResult::kSuccess, "72h超时");
    expired += 1;
  }
  return Result<int>::Ok(expired);
}

Result<int> ReservationService::RemindUnconfirmed() {
  const Time now = clock_->Now();
  Result<std::vector<Reservation>> list =
      reservations_->FindPendingUnreminded(now - kRemindAfter);
  if (!list.ok()) return Result<int>::Fail(list.status.code,
                                           list.status.message);
  int reminded = 0;
  for (Reservation r : list.value) {
    Result<Product> p = products_->FindById(r.product_id);
    if (!p.ok()) continue;
    notifications_->Send(
        p.value.seller_id, "RESERVATION_REMIND",
        "有一条预约已超过24小时未确认（商品#" +
            std::to_string(r.product_id) + "），72小时后将自动失效",
        "RESERVATION", r.id);
    r.reminded_at = now;
    reservations_->Update(r);
    audit_->LogSystem("REMIND_RESERVATION", "RESERVATION", r.id,
                      OpResult::kSuccess, "24h提醒");
    reminded += 1;
  }
  return Result<int>::Ok(reminded);
}

Result<std::vector<Reservation>> ReservationService::ListMine(
    Id actor_id) {
  return reservations_->ListByBuyer(actor_id);
}

Result<std::vector<Reservation>> ReservationService::ListForSeller(
    Id seller_id) {
  return reservations_->ListBySeller(seller_id);
}

Result<std::vector<Reservation>> ReservationService::ListForProduct(
    Id actor_id, Id product_id) {
  Result<Product> p = products_->FindById(product_id);
  if (!p.ok()) {
    return Result<std::vector<Reservation>>::Fail(p.status.code,
                                                  p.status.message);
  }
  if (p.value.seller_id != actor_id) {
    return Result<std::vector<Reservation>>::Fail(
        ErrorCode::kPermissionDenied, "只有卖家可查看商品预约列表");
  }
  return reservations_->ListByProduct(product_id);
}

}  // namespace se
