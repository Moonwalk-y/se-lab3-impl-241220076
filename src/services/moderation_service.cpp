// Copyright 2026 Yin Yue (241220076). All rights reserved.
#include <string>

#include "se/services/moderation_service.h"

#include "se/services/auth_service.h"

namespace se {
namespace {

constexpr Time kBan7Days = 7 * kSecondsPerDay;
constexpr Time kBan30Days = 30 * kSecondsPerDay;
// 实现期假设：发布限制默认7天（需求未明确时长，报告中标注）。
constexpr Time kPublishRestrictDuration = 7 * kSecondsPerDay;

}  // namespace

Result<User> ModerationService::LoadAdmin(Id admin_id) {
  Result<User> u = users_->FindById(admin_id);
  if (!u.ok()) return u;
  Status perm = RequireAdminRole(u.value);
  if (!perm.ok()) return Result<User>::Fail(perm.code, perm.message);
  return u;
}

Result<std::vector<Report>> ModerationService::ListReports(
    Id admin_id, bool pending_only) {
  Result<User> admin = LoadAdmin(admin_id);
  if (!admin.ok()) {
    return Result<std::vector<Report>>::Fail(admin.status.code,
                                             admin.status.message);
  }
  if (pending_only) return reports_->ListByStatus(ReportStatus::kPending);
  return reports_->ListAll();
}

Status ModerationService::StartInvestigation(Id admin_id, Id report_id) {
  Result<User> admin = LoadAdmin(admin_id);
  if (!admin.ok()) return admin.status;
  Result<Report> rr = reports_->FindById(report_id);
  if (!rr.ok()) return rr.status;
  Report r = rr.value;
  if (r.status != ReportStatus::kPending) {
    return Status::Fail(ErrorCode::kStateInvalid,
                        "仅待处理举报可开始调查");
  }
  r.status = ReportStatus::kInvestigating;
  r.handler_id = admin_id;
  Status s = reports_->Update(r);
  if (!s.ok()) return s;
  audit_->LogUser(admin_id, "INVESTIGATE_REPORT", "REPORT", report_id,
                  OpResult::kSuccess, "");
  return Status::Ok();
}

Status ModerationService::RejectReport(Id admin_id, Id report_id,
                                       const std::string& reason) {
  Result<User> admin = LoadAdmin(admin_id);
  if (!admin.ok()) return admin.status;
  if (reason.empty()) {
    return Status::Fail(ErrorCode::kInvalidInput, "驳回必须填写原因");
  }
  Result<Report> rr = reports_->FindById(report_id);
  if (!rr.ok()) return rr.status;
  Report r = rr.value;
  if (r.status != ReportStatus::kPending &&
      r.status != ReportStatus::kInvestigating) {
    return Status::Fail(ErrorCode::kStateInvalid, "举报已结案");
  }
  r.status = ReportStatus::kRejected;
  r.handler_id = admin_id;
  r.result = reason;
  Status s = reports_->Update(r);
  if (!s.ok()) return s;
  if (r.reporter_id != 0) {
    notifications_->Send(r.reporter_id, "REPORT_REJECTED",
                         "您的举报#" + std::to_string(r.id) +
                             "被驳回：" + reason,
                         "REPORT", r.id);
  }
  audit_->LogUser(admin_id, "REJECT_REPORT", "REPORT", report_id,
                  OpResult::kSuccess, reason);
  return Status::Ok();
}

Status ModerationService::ResolveReport(Id admin_id, Id report_id,
                                        const std::string& result_text) {
  Result<User> admin = LoadAdmin(admin_id);
  if (!admin.ok()) return admin.status;
  if (result_text.empty()) {
    return Status::Fail(ErrorCode::kInvalidInput, "结案说明必填");
  }
  Result<Report> rr = reports_->FindById(report_id);
  if (!rr.ok()) return rr.status;
  Report r = rr.value;
  if (r.target_type == TargetType::kTrade) {
    return Status::Fail(ErrorCode::kInvalidInput,
                        "交易纠纷请使用裁决功能（resolve-dispute）");
  }
  if (r.status != ReportStatus::kPending &&
      r.status != ReportStatus::kInvestigating) {
    return Status::Fail(ErrorCode::kStateInvalid, "举报已结案");
  }
  r.status = ReportStatus::kResolved;
  r.handler_id = admin_id;
  r.result = result_text;
  Status s = reports_->Update(r);
  if (!s.ok()) return s;
  if (r.reporter_id != 0) {
    notifications_->Send(r.reporter_id, "REPORT_RESOLVED",
                         "您的举报#" + std::to_string(r.id) +
                             "已处理：" + result_text,
                         "REPORT", r.id);
  }
  audit_->LogUser(admin_id, "RESOLVE_REPORT", "REPORT", report_id,
                  OpResult::kSuccess, result_text);
  return Status::Ok();
}

Status ModerationService::ResolveTradeDispute(Id admin_id, Id report_id,
                                              bool complete,
                                              const std::string& reason) {
  Result<User> admin = LoadAdmin(admin_id);
  if (!admin.ok()) return admin.status;
  Result<Report> rr = reports_->FindById(report_id);
  if (!rr.ok()) return rr.status;
  Report r = rr.value;
  if (r.target_type != TargetType::kTrade) {
    return Status::Fail(ErrorCode::kInvalidInput, "该举报不是交易纠纷");
  }
  if (r.status == ReportStatus::kResolved ||
      r.status == ReportStatus::kRejected) {
    return Status::Fail(ErrorCode::kStateInvalid, "纠纷已结案");
  }
  Status s = trades_->AdminCloseTrade(admin_id, r.target_id, complete,
                                      reason);
  if (!s.ok()) return s;
  r.status = ReportStatus::kResolved;
  r.handler_id = admin_id;
  r.result = (complete ? "裁决完成：" : "裁决取消：") + reason;
  s = reports_->Update(r);
  if (!s.ok()) return s;
  audit_->LogUser(admin_id, "RESOLVE_DISPUTE", "REPORT", report_id,
                  OpResult::kSuccess, r.result);
  return Status::Ok();
}

Status ModerationService::Punish(Id admin_id, Id user_id, PenaltyType type,
                                 const std::string& reason,
                                 const std::string& evidence_ref) {
  Result<User> admin = LoadAdmin(admin_id);
  if (!admin.ok()) return admin.status;
  if (reason.empty() || evidence_ref.empty()) {
    return Status::Fail(ErrorCode::kInvalidInput,
                        "处罚必须填写原因和证据引用");
  }
  Result<User> ur = users_->FindById(user_id);
  if (!ur.ok()) return ur.status;
  User u = ur.value;
  if (u.role == Role::kAdmin) {
    return Status::Fail(ErrorCode::kPermissionDenied,
                        "不能处罚管理员账号");
  }
  const Time now = clock_->Now();
  Penalty pen;
  pen.user_id = user_id;
  pen.type = type;
  pen.reason = reason;
  pen.evidence_ref = evidence_ref;
  pen.operator_id = admin_id;
  pen.start_at = now;
  std::string effect;
  switch (type) {
    case PenaltyType::kWarning:
      pen.end_at = now;
      effect = "警告";
      break;
    case PenaltyType::kBan7d:
      u.ban_until = now + kBan7Days;
      pen.end_at = u.ban_until;
      effect = "封禁7天";
      break;
    case PenaltyType::kBan30d:
      u.ban_until = now + kBan30Days;
      pen.end_at = u.ban_until;
      effect = "封禁30天";
      break;
    case PenaltyType::kBanPermanent:
      u.ban_permanent = true;
      pen.end_at = 0;
      effect = "永久封禁";
      break;
    case PenaltyType::kPublishRestrict:
      u.publish_restricted = true;
      pen.end_at = now + kPublishRestrictDuration;
      effect = "限制发布7天";
      break;
  }
  Result<Id> pid = penalties_->Insert(pen);
  if (!pid.ok()) return pid.status;
  Status s = users_->Update(u);
  if (!s.ok()) return s;
  notifications_->Send(
      user_id, "PENALTY",
      "您受到处罚：" + effect + "，原因：" + reason + "（处罚#" +
          std::to_string(pid.value) + "）",
      "PENALTY", pid.value);
  audit_->LogUser(admin_id, "PUNISH", "USER", user_id,
                  OpResult::kSuccess, effect + ":" + reason);
  return Status::Ok();
}

Result<int> ModerationService::RestoreIfExpired() {
  const Time now = clock_->Now();
  Result<std::vector<User>> list = users_->ListAll();
  if (!list.ok()) return Result<int>::Fail(list.status.code,
                                           list.status.message);
  int restored = 0;
  for (User u : list.value) {
    bool changed = false;
    if (u.ban_until > 0 && now >= u.ban_until) {
      u.ban_until = 0;
      changed = true;
      notifications_->Send(u.id, "BAN_RESTORED",
                           "封禁已到期，账号恢复正常使用", "USER", u.id);
    }
    if (u.publish_restricted) {
      Result<std::vector<Penalty>> pens =
          penalties_->ListByUserAndType(u.id,
                                        PenaltyType::kPublishRestrict);
      if (pens.ok()) {
        for (const Penalty& pen : pens.value) {
          if (pen.end_at > 0 && now >= pen.end_at) {
            u.publish_restricted = false;
            changed = true;
            notifications_->Send(u.id, "PUBLISH_RESTORED",
                                 "发布限制已到期解除", "USER", u.id);
            break;
          }
        }
      }
    }
    if (changed) {
      Status s = users_->Update(u);
      if (s.ok()) {
        audit_->LogSystem("RESTORE_USER", "USER", u.id,
                          OpResult::kSuccess, "处罚到期自动恢复");
        restored += 1;
      }
    }
  }
  return Result<int>::Ok(restored);
}

Result<Id> ModerationService::AddCategory(Id admin_id,
                                          const std::string& name,
                                          Id parent_id, int sort_order) {
  Result<User> admin = LoadAdmin(admin_id);
  if (!admin.ok()) return Result<Id>::Fail(admin.status.code,
                                           admin.status.message);
  if (name.empty()) {
    return Result<Id>::Fail(ErrorCode::kInvalidInput, "分类名必填");
  }
  Result<bool> dup = categories_->ExistsName(name, 0);
  if (dup.ok() && dup.value) {
    return Result<Id>::Fail(ErrorCode::kDuplicate, "分类名已存在");
  }
  if (parent_id != 0) {
    Result<Category> parent = categories_->FindById(parent_id);
    if (!parent.ok()) {
      return Result<Id>::Fail(ErrorCode::kInvalidInput, "父分类不存在");
    }
  }
  Category c;
  c.name = name;
  c.parent_id = parent_id;
  c.enabled = true;
  c.sort_order = sort_order;
  Result<Id> id = categories_->Insert(c);
  if (!id.ok()) return id;
  audit_->LogUser(admin_id, "ADD_CATEGORY", "CATEGORY", id.value,
                  OpResult::kSuccess, name);
  return id;
}

Status ModerationService::UpdateCategory(Id admin_id, Id category_id,
                                         const std::string& name,
                                         bool enabled, int sort_order) {
  Result<User> admin = LoadAdmin(admin_id);
  if (!admin.ok()) return admin.status;
  Result<Category> cr = categories_->FindById(category_id);
  if (!cr.ok()) return cr.status;
  Category c = cr.value;
  if (name.empty()) {
    return Status::Fail(ErrorCode::kInvalidInput, "分类名必填");
  }
  Result<bool> dup = categories_->ExistsName(name, category_id);
  if (dup.ok() && dup.value) {
    return Status::Fail(ErrorCode::kDuplicate, "分类名已存在");
  }
  c.name = name;
  c.enabled = enabled;
  c.sort_order = sort_order;
  Status s = categories_->Update(c);
  if (!s.ok()) return s;
  audit_->LogUser(admin_id, "UPDATE_CATEGORY", "CATEGORY", category_id,
                  OpResult::kSuccess,
                  name + (enabled ? " 启用" : " 停用"));
  return Status::Ok();
}

Result<std::vector<User>> ModerationService::ListUsers(Id admin_id) {
  Result<User> admin = LoadAdmin(admin_id);
  if (!admin.ok()) {
    return Result<std::vector<User>>::Fail(admin.status.code,
                                           admin.status.message);
  }
  return users_->ListAll();
}

Result<std::vector<Penalty>> ModerationService::ListPenalties(
    Id admin_id, Id user_id) {
  Result<User> admin = LoadAdmin(admin_id);
  if (!admin.ok()) {
    return Result<std::vector<Penalty>>::Fail(admin.status.code,
                                              admin.status.message);
  }
  if (user_id != 0) return penalties_->ListByUser(user_id);
  return penalties_->ListAll();
}

}  // namespace se
