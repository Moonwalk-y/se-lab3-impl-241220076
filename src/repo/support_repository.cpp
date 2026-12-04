// Copyright 2026 Yin Yue (241220076). All rights reserved.
#include "se/repo/support_repository.h"

#include <string>
#include <utility>
#include <vector>

namespace se {
namespace {

const char* kNotifCols =
"id, user_id, type, content, related_type, related_id, is_read,"
" created_at";
const char* kAuditCols =
"id, operator_id, operator_type, action, target_type, target_id,"
" result, detail, created_at";

Notification MapNotification(Database::Stmt* s) {
  Notification n;
  n.id = s->ColumnInt(0);
  n.user_id = s->ColumnInt(1);
  n.type = s->ColumnText(2);
  n.content = s->ColumnText(3);
  n.related_type = s->ColumnText(4);
  n.related_id = s->ColumnInt(5);
  n.is_read = s->ColumnInt(6) != 0;
  n.created_at = s->ColumnInt(7);
  return n;
}

AuditLog MapAuditLog(Database::Stmt* s) {
  AuditLog a;
  a.id = s->ColumnInt(0);
  a.operator_id = s->ColumnInt(1);
  const std::string ot = s->ColumnText(2);
  a.operator_type =
      ot == "SYSTEM" ? OperatorType::kSystem : OperatorType::kUser;
  a.action = s->ColumnText(3);
  a.target_type = s->ColumnText(4);
  a.target_id = s->ColumnInt(5);
  a.result =
      s->ColumnText(6) == "SUCCESS" ? OpResult::kSuccess : OpResult::kFailure;
  a.detail = s->ColumnText(7);
  a.created_at = s->ColumnInt(8);
  return a;
}

}  // namespace

Result<Id> SqliteNotificationRepository::Insert(const Notification& n) {
  Database::Stmt s;
  Status st = db_->Prepare(
      "INSERT INTO notification(user_id, type, content, related_type,"
      " related_id, is_read, created_at) VALUES(?1,?2,?3,?4,?5,?6,?7)",
      &s);
  if (!st.ok()) return Result<Id>::Fail(st.code, st.message);
  s.BindInt(1, n.user_id);
  s.BindText(2, n.type);
  s.BindText(3, n.content);
  s.BindText(4, n.related_type);
  s.BindInt(5, n.related_id);
  s.BindInt(6, n.is_read ? 1 : 0);
  s.BindInt(7, n.created_at);
  if (s.Step() != Database::Stmt::StepResult::kDone) {
    return Result<Id>::Fail(ErrorCode::kInternal, db_->LastError());
  }
  return Result<Id>::Ok(db_->LastInsertRowId());
}

Result<Notification> SqliteNotificationRepository::FindById(Id id) {
  Database::Stmt s;
  Status st = db_->Prepare(std::string("SELECT ") + kNotifCols +
                               " FROM notification WHERE id=?1",
                           &s);
  if (!st.ok()) return Result<Notification>::Fail(st.code, st.message);
  s.BindInt(1, id);
  auto r = s.Step();
  if (r == Database::Stmt::StepResult::kRow) {
    return Result<Notification>::Ok(MapNotification(&s));
  }
  if (r == Database::Stmt::StepResult::kDone) {
    return Result<Notification>::Fail(ErrorCode::kNotFound, "通知不存在");
  }
  return Result<Notification>::Fail(ErrorCode::kInternal,
                                    db_->LastError());
}

Result<std::vector<Notification>>
SqliteNotificationRepository::ListByUser(Id user_id, bool unread_only) {
  std::string sql = std::string("SELECT ") + kNotifCols +
                    " FROM notification WHERE user_id=?1";
  if (unread_only) sql += " AND is_read=0";
  sql += " ORDER BY id DESC";
  Database::Stmt s;
  Status st = db_->Prepare(sql, &s);
  if (!st.ok()) {
    return Result<std::vector<Notification>>::Fail(st.code, st.message);
  }
  s.BindInt(1, user_id);
  std::vector<Notification> out;
  auto r = s.Step();
  while (r == Database::Stmt::StepResult::kRow) {
    out.push_back(MapNotification(&s));
    r = s.Step();
  }
  if (r == Database::Stmt::StepResult::kError) {
    return Result<std::vector<Notification>>::Fail(ErrorCode::kInternal,
                                                   db_->LastError());
  }
  return Result<std::vector<Notification>>::Ok(std::move(out));
}

Status SqliteNotificationRepository::MarkRead(Id id) {
  Database::Stmt s;
  Status st = db_->Prepare(
      "UPDATE notification SET is_read=1 WHERE id=?1", &s);
  if (!st.ok()) return st;
  s.BindInt(1, id);
  if (s.Step() != Database::Stmt::StepResult::kDone) {
    return Status::Fail(ErrorCode::kInternal, db_->LastError());
  }
  if (db_->Changes() == 0) {
    return Status::Fail(ErrorCode::kNotFound, "通知不存在");
  }
  return Status::Ok();
}

Result<int> SqliteNotificationRepository::CountUnread(Id user_id) {
  Database::Stmt s;
  Status st = db_->Prepare(
      "SELECT COUNT(*) FROM notification WHERE user_id=?1 AND is_read=0",
      &s);
  if (!st.ok()) return Result<int>::Fail(st.code, st.message);
  s.BindInt(1, user_id);
  if (s.Step() != Database::Stmt::StepResult::kRow) {
    return Result<int>::Fail(ErrorCode::kInternal, db_->LastError());
  }
  return Result<int>::Ok(static_cast<int>(s.ColumnInt(0)));
}

Result<Id> SqliteAuditLogRepository::Append(const AuditLog& log) {
  Database::Stmt s;
  Status st = db_->Prepare(
      "INSERT INTO audit_log(operator_id, operator_type, action,"
      " target_type, target_id, result, detail, created_at)"
      " VALUES(?1,?2,?3,?4,?5,?6,?7,?8)",
      &s);
  if (!st.ok()) return Result<Id>::Fail(st.code, st.message);
  s.BindInt(1, log.operator_id);
  s.BindText(2, ToString(log.operator_type));
  s.BindText(3, log.action);
  s.BindText(4, log.target_type);
  s.BindInt(5, log.target_id);
  s.BindText(6, ToString(log.result));
  s.BindText(7, log.detail);
  s.BindInt(8, log.created_at);
  if (s.Step() != Database::Stmt::StepResult::kDone) {
    return Result<Id>::Fail(ErrorCode::kInternal, db_->LastError());
  }
  return Result<Id>::Ok(db_->LastInsertRowId());
}

Result<std::vector<AuditLog>> SqliteAuditLogRepository::Query(
    const AuditQuery& q) {
  std::string sql = std::string("SELECT ") + kAuditCols +
                    " FROM audit_log WHERE 1=1";
  if (q.operator_id != 0) sql += " AND operator_id=?";
  if (!q.action.empty()) sql += " AND action=?";
  if (!q.target_type.empty()) sql += " AND target_type=?";
  if (q.target_id != 0) sql += " AND target_id=?";
  if (q.since > 0) sql += " AND created_at>=?";
  if (q.until > 0) sql += " AND created_at<=?";
  sql += " ORDER BY id DESC";
  if (q.limit > 0) sql += " LIMIT ?";
  Database::Stmt s;
  Status st = db_->Prepare(sql, &s);
  if (!st.ok()) {
    return Result<std::vector<AuditLog>>::Fail(st.code, st.message);
  }
  int bi = 1;
  if (q.operator_id != 0) s.BindInt(bi++, q.operator_id);
  if (!q.action.empty()) s.BindText(bi++, q.action);
  if (!q.target_type.empty()) s.BindText(bi++, q.target_type);
  if (q.target_id != 0) s.BindInt(bi++, q.target_id);
  if (q.since > 0) s.BindInt(bi++, q.since);
  if (q.until > 0) s.BindInt(bi++, q.until);
  if (q.limit > 0) s.BindInt(bi++, q.limit);
  std::vector<AuditLog> out;
  auto r = s.Step();
  while (r == Database::Stmt::StepResult::kRow) {
    out.push_back(MapAuditLog(&s));
    r = s.Step();
  }
  if (r == Database::Stmt::StepResult::kError) {
    return Result<std::vector<AuditLog>>::Fail(ErrorCode::kInternal,
                                               db_->LastError());
  }
  return Result<std::vector<AuditLog>>::Ok(std::move(out));
}

}  // namespace se
