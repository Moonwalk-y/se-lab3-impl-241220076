// Copyright 2026 Yin Yue (241220076). All rights reserved.
#include <string>
#include <utility>
#include <vector>

#include "se/repo/user_repository.h"

namespace se {
namespace {

const char* kUserCols =
"id, username, password_hash, salt, role, ban_until, ban_permanent,"
" publish_restricted, reserve_blocked_until, login_fail_count,"
" lock_until";

User MapUser(Database::Stmt* s) {
  User u;
  u.id = s->ColumnInt(0);
  u.username = s->ColumnText(1);
  u.password_hash = s->ColumnText(2);
  u.salt = s->ColumnText(3);
  ParseRole(s->ColumnText(4), &u.role);
  u.ban_until = s->ColumnInt(5);
  u.ban_permanent = s->ColumnInt(6) != 0;
  u.publish_restricted = s->ColumnInt(7) != 0;
  u.reserve_blocked_until = s->ColumnInt(8);
  u.login_fail_count = static_cast<int>(s->ColumnInt(9));
  u.lock_until = s->ColumnInt(10);
  return u;
}

Category MapCategory(Database::Stmt* s) {
  Category c;
  c.id = s->ColumnInt(0);
  c.name = s->ColumnText(1);
  c.parent_id = s->ColumnInt(2);
  c.enabled = s->ColumnInt(3) != 0;
  c.sort_order = static_cast<int>(s->ColumnInt(4));
  return c;
}

}  // namespace

Result<User> SqliteUserRepository::FindById(Id id) {
  Database::Stmt s;
  Status st = db_->Prepare(
      std::string("SELECT ") + kUserCols + " FROM user WHERE id=?1", &s);
  if (!st.ok()) return Result<User>::Fail(st.code, st.message);
  s.BindInt(1, id);
  auto r = s.Step();
  if (r == Database::Stmt::StepResult::kRow) {
    return Result<User>::Ok(MapUser(&s));
  }
  if (r == Database::Stmt::StepResult::kDone) {
    return Result<User>::Fail(ErrorCode::kNotFound, "用户不存在");
  }
  return Result<User>::Fail(ErrorCode::kInternal, db_->LastError());
}

Result<User> SqliteUserRepository::FindByUsername(
    const std::string& username) {
  Database::Stmt s;
  Status st = db_->Prepare(std::string("SELECT ") + kUserCols +
                               " FROM user WHERE username=?1",
                           &s);
  if (!st.ok()) return Result<User>::Fail(st.code, st.message);
  s.BindText(1, username);
  auto r = s.Step();
  if (r == Database::Stmt::StepResult::kRow) {
    return Result<User>::Ok(MapUser(&s));
  }
  if (r == Database::Stmt::StepResult::kDone) {
    return Result<User>::Fail(ErrorCode::kNotFound, "用户不存在");
  }
  return Result<User>::Fail(ErrorCode::kInternal, db_->LastError());
}

Result<Id> SqliteUserRepository::Insert(const User& user) {
  Database::Stmt s;
  Status st = db_->Prepare(
      "INSERT INTO user(username, password_hash, salt, role, ban_until,"
      " ban_permanent, publish_restricted, reserve_blocked_until,"
      " login_fail_count, lock_until)"
      " VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10)",
      &s);
  if (!st.ok()) return Result<Id>::Fail(st.code, st.message);
  s.BindText(1, user.username);
  s.BindText(2, user.password_hash);
  s.BindText(3, user.salt);
  s.BindText(4, ToString(user.role));
  s.BindInt(5, user.ban_until);
  s.BindInt(6, user.ban_permanent ? 1 : 0);
  s.BindInt(7, user.publish_restricted ? 1 : 0);
  s.BindInt(8, user.reserve_blocked_until);
  s.BindInt(9, user.login_fail_count);
  s.BindInt(10, user.lock_until);
  if (s.Step() != Database::Stmt::StepResult::kDone) {
    return Result<Id>::Fail(ErrorCode::kInternal, db_->LastError());
  }
  return Result<Id>::Ok(db_->LastInsertRowId());
}

Status SqliteUserRepository::Update(const User& user) {
  Database::Stmt s;
  Status st = db_->Prepare(
      "UPDATE user SET username=?2, password_hash=?3, salt=?4, role=?5,"
      " ban_until=?6, ban_permanent=?7, publish_restricted=?8,"
      " reserve_blocked_until=?9, login_fail_count=?10, lock_until=?11"
      " WHERE id=?1",
      &s);
  if (!st.ok()) return st;
  s.BindInt(1, user.id);
  s.BindText(2, user.username);
  s.BindText(3, user.password_hash);
  s.BindText(4, user.salt);
  s.BindText(5, ToString(user.role));
  s.BindInt(6, user.ban_until);
  s.BindInt(7, user.ban_permanent ? 1 : 0);
  s.BindInt(8, user.publish_restricted ? 1 : 0);
  s.BindInt(9, user.reserve_blocked_until);
  s.BindInt(10, user.login_fail_count);
  s.BindInt(11, user.lock_until);
  if (s.Step() != Database::Stmt::StepResult::kDone) {
    return Status::Fail(ErrorCode::kInternal, db_->LastError());
  }
  return Status::Ok();
}

Result<std::vector<User>> SqliteUserRepository::ListAll() {
  Database::Stmt s;
  Status st = db_->Prepare(
      std::string("SELECT ") + kUserCols + " FROM user ORDER BY id", &s);
  if (!st.ok()) {
    return Result<std::vector<User>>::Fail(st.code, st.message);
  }
  std::vector<User> out;
  while (s.Step() == Database::Stmt::StepResult::kRow) {
    out.push_back(MapUser(&s));
  }
  return Result<std::vector<User>>::Ok(std::move(out));
}

Result<int> SqliteUserRepository::Count() {
  Database::Stmt s;
  Status st = db_->Prepare("SELECT COUNT(*) FROM user", &s);
  if (!st.ok()) return Result<int>::Fail(st.code, st.message);
  if (s.Step() != Database::Stmt::StepResult::kRow) {
    return Result<int>::Fail(ErrorCode::kInternal, db_->LastError());
  }
  return Result<int>::Ok(static_cast<int>(s.ColumnInt(0)));
}

Result<Category> SqliteCategoryRepository::FindById(Id id) {
  Database::Stmt s;
  Status st = db_->Prepare(
      "SELECT id, name, parent_id, enabled, sort_order FROM category"
      " WHERE id=?1",
      &s);
  if (!st.ok()) return Result<Category>::Fail(st.code, st.message);
  s.BindInt(1, id);
  auto r = s.Step();
  if (r == Database::Stmt::StepResult::kRow) {
    return Result<Category>::Ok(MapCategory(&s));
  }
  if (r == Database::Stmt::StepResult::kDone) {
    return Result<Category>::Fail(ErrorCode::kNotFound, "分类不存在");
  }
  return Result<Category>::Fail(ErrorCode::kInternal, db_->LastError());
}

Result<std::vector<Category>> SqliteCategoryRepository::ListAll() {
  Database::Stmt s;
  Status st = db_->Prepare(
      "SELECT id, name, parent_id, enabled, sort_order FROM category"
      " ORDER BY sort_order, id",
      &s);
  if (!st.ok()) {
    return Result<std::vector<Category>>::Fail(st.code, st.message);
  }
  std::vector<Category> out;
  while (s.Step() == Database::Stmt::StepResult::kRow) {
    out.push_back(MapCategory(&s));
  }
  return Result<std::vector<Category>>::Ok(std::move(out));
}

Result<Id> SqliteCategoryRepository::Insert(const Category& category) {
  Database::Stmt s;
  Status st = db_->Prepare(
      "INSERT INTO category(name, parent_id, enabled, sort_order)"
      " VALUES(?1,?2,?3,?4)",
      &s);
  if (!st.ok()) return Result<Id>::Fail(st.code, st.message);
  s.BindText(1, category.name);
  s.BindInt(2, category.parent_id);
  s.BindInt(3, category.enabled ? 1 : 0);
  s.BindInt(4, category.sort_order);
  if (s.Step() != Database::Stmt::StepResult::kDone) {
    return Result<Id>::Fail(ErrorCode::kInternal, db_->LastError());
  }
  return Result<Id>::Ok(db_->LastInsertRowId());
}

Status SqliteCategoryRepository::Update(const Category& category) {
  Database::Stmt s;
  Status st = db_->Prepare(
      "UPDATE category SET name=?2, parent_id=?3, enabled=?4,"
      " sort_order=?5 WHERE id=?1",
      &s);
  if (!st.ok()) return st;
  s.BindInt(1, category.id);
  s.BindText(2, category.name);
  s.BindInt(3, category.parent_id);
  s.BindInt(4, category.enabled ? 1 : 0);
  s.BindInt(5, category.sort_order);
  if (s.Step() != Database::Stmt::StepResult::kDone) {
    return Status::Fail(ErrorCode::kInternal, db_->LastError());
  }
  return Status::Ok();
}

Result<bool> SqliteCategoryRepository::ExistsName(const std::string& name,
                                                  Id exclude_id) {
  Database::Stmt s;
  Status st = db_->Prepare(
      "SELECT COUNT(*) FROM category WHERE name=?1 AND id<>?2", &s);
  if (!st.ok()) return Result<bool>::Fail(st.code, st.message);
  s.BindText(1, name);
  s.BindInt(2, exclude_id);
  if (s.Step() != Database::Stmt::StepResult::kRow) {
    return Result<bool>::Fail(ErrorCode::kInternal, db_->LastError());
  }
  return Result<bool>::Ok(s.ColumnInt(0) > 0);
}

}  // namespace se
