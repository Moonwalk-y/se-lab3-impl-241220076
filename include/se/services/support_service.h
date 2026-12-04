// Copyright 2026 Yin Yue (241220076). All rights reserved.
// 横切服务：审计日志与站内通知。
// 对应 UML AuditLogService / NotificationService。
#ifndef SE_SERVICES_SUPPORT_SERVICE_H_
#define SE_SERVICES_SUPPORT_SERVICE_H_

#include <string>
#include <vector>

#include "se/core/clock.h"
#include "se/core/result.h"
#include "se/domain/entities.h"
#include "se/repo/support_repository.h"
#include "se/repo/user_repository.h"

namespace se {

class AuditLogService {
 public:
  AuditLogService(UserRepository* users, AuditLogRepository* logs,
                  Clock* clock)
      : users_(users), logs_(logs), clock_(clock) {}

  // 用户操作留痕（含失败操作，REQ-018 横切关注点）。
  Status LogUser(Id operator_id, const std::string& action,
                 const std::string& target_type, Id target_id,
                 OpResult result, const std::string& detail);
  // 系统自动操作（定时任务），operator_id=0。
  Status LogSystem(const std::string& action,
                   const std::string& target_type, Id target_id,
                   OpResult result, const std::string& detail);
  // 仅管理员可查询（服务端强制校验）。
  Result<std::vector<AuditLog>> Query(Id actor_id, const AuditQuery& q);

 private:
  UserRepository* users_;
  AuditLogRepository* logs_;
  Clock* clock_;
};

class NotificationService {
 public:
  NotificationService(NotificationRepository* notifications, Clock* clock)
      : notifications_(notifications), clock_(clock) {}

  Status Send(Id user_id, const std::string& type,
              const std::string& content, const std::string& related_type,
              Id related_id);
  Result<std::vector<Notification>> List(Id actor_id, bool unread_only);
  Status MarkRead(Id actor_id, Id notification_id);
  Result<int> CountUnread(Id actor_id);

 private:
  NotificationRepository* notifications_;
  Clock* clock_;
};

}  // namespace se

#endif  // SE_SERVICES_SUPPORT_SERVICE_H_
