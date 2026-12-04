// Copyright 2026 Yin Yue (241220076). All rights reserved.
// 通知与审计日志仓储（横切关注点）。
#ifndef SE_REPO_SUPPORT_REPOSITORY_H_
#define SE_REPO_SUPPORT_REPOSITORY_H_

#include <string>
#include <vector>

#include "se/core/database.h"
#include "se/core/result.h"
#include "se/domain/entities.h"

namespace se {

class NotificationRepository {
 public:
  virtual ~NotificationRepository() = default;
  virtual Result<Id> Insert(const Notification& n) = 0;
  virtual Result<Notification> FindById(Id id) = 0;
  virtual Result<std::vector<Notification>> ListByUser(
      Id user_id, bool unread_only) = 0;
  virtual Status MarkRead(Id id) = 0;
  virtual Result<int> CountUnread(Id user_id) = 0;
};

class SqliteNotificationRepository : public NotificationRepository {
 public:
  explicit SqliteNotificationRepository(Database* db) : db_(db) {}
  Result<Id> Insert(const Notification& n) override;
  Result<Notification> FindById(Id id) override;
  Result<std::vector<Notification>> ListByUser(Id user_id,
                                               bool unread_only) override;
  Status MarkRead(Id id) override;
  Result<int> CountUnread(Id user_id) override;

 private:
  Database* db_;
};

// 审计日志查询条件（空/0 表示不限）。
struct AuditQuery {
  Id operator_id = 0;
  std::string action;
  std::string target_type;
  Id target_id = 0;
  Time since = 0;
  Time until = 0;
  int limit = 0;
};

class AuditLogRepository {
 public:
  virtual ~AuditLogRepository() = default;
  virtual Result<Id> Append(const AuditLog& log) = 0;
  virtual Result<std::vector<AuditLog>> Query(const AuditQuery& q) = 0;
};

class SqliteAuditLogRepository : public AuditLogRepository {
 public:
  explicit SqliteAuditLogRepository(Database* db) : db_(db) {}
  Result<Id> Append(const AuditLog& log) override;
  Result<std::vector<AuditLog>> Query(const AuditQuery& q) override;

 private:
  Database* db_;
};

}  // namespace se

#endif  // SE_REPO_SUPPORT_REPOSITORY_H_
