// Copyright 2026 Yin Yue (241220076). All rights reserved.
#include <string>

#include "se/services/support_service.h"

namespace se {

Status AuditLogService::LogUser(Id operator_id, const std::string& action,
                                const std::string& target_type,
                                Id target_id, OpResult result,
                                const std::string& detail) {
  AuditLog log;
  log.operator_id = operator_id;
  log.operator_type = OperatorType::kUser;
  log.action = action;
  log.target_type = target_type;
  log.target_id = target_id;
  log.result = result;
  log.detail = detail;
  log.created_at = clock_->Now();
  Result<Id> r = logs_->Append(log);
  return r.status;
}

Status AuditLogService::LogSystem(const std::string& action,
                                  const std::string& target_type,
                                  Id target_id, OpResult result,
                                  const std::string& detail) {
  AuditLog log;
  log.operator_id = 0;
  log.operator_type = OperatorType::kSystem;
  log.action = action;
  log.target_type = target_type;
  log.target_id = target_id;
  log.result = result;
  log.detail = detail;
  log.created_at = clock_->Now();
  Result<Id> r = logs_->Append(log);
  return r.status;
}

Result<std::vector<AuditLog>> AuditLogService::Query(
    Id actor_id, const AuditQuery& q) {
  Result<User> actor = users_->FindById(actor_id);
  if (!actor.ok()) {
    return Result<std::vector<AuditLog>>::Fail(actor.status.code,
                                               actor.status.message);
  }
  if (actor.value.role != Role::kAdmin) {
    return Result<std::vector<AuditLog>>::Fail(
        ErrorCode::kPermissionDenied, "仅管理员可查询审计日志");
  }
  return logs_->Query(q);
}

Status NotificationService::Send(Id user_id, const std::string& type,
                                 const std::string& content,
                                 const std::string& related_type,
                                 Id related_id) {
  if (user_id == 0) return Status::Ok();  // 系统通知无接收者时跳过
  Notification n;
  n.user_id = user_id;
  n.type = type;
  n.content = content;
  n.related_type = related_type;
  n.related_id = related_id;
  n.is_read = false;
  n.created_at = clock_->Now();
  Result<Id> r = notifications_->Insert(n);
  return r.status;
}

Result<std::vector<Notification>> NotificationService::List(
    Id actor_id, bool unread_only) {
  return notifications_->ListByUser(actor_id, unread_only);
}

Status NotificationService::MarkRead(Id actor_id, Id notification_id) {
  Result<Notification> n = notifications_->FindById(notification_id);
  if (!n.ok()) return n.status;
  if (n.value.user_id != actor_id) {
    return Status::Fail(ErrorCode::kPermissionDenied,
                        "只能操作自己的通知");
  }
  return notifications_->MarkRead(notification_id);
}

Result<int> NotificationService::CountUnread(Id actor_id) {
  return notifications_->CountUnread(actor_id);
}

}  // namespace se
