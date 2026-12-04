// Copyright 2026 Yin Yue (241220076). All rights reserved.
#include "se/core/database.h"

#include <sqlite3.h>
#include <string>
#include <utility>
#include <vector>

namespace se {

Database::Database(const std::string& path) {
  const int flags =
      SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX;
  if (sqlite3_open_v2(path.c_str(), &db_, flags, nullptr) != SQLITE_OK) {
    if (db_ != nullptr) {
      sqlite3_close(db_);
      db_ = nullptr;
    }
    return;
  }
  // 并发写冲突时最多等 5 秒（配合守卫更新实现 REQ-019）。
  sqlite3_busy_timeout(db_, 5000);
}

Database::~Database() {
  if (db_ != nullptr) sqlite3_close(db_);
}

Status Database::Exec(const std::string& sql) {
  char* err = nullptr;
  if (sqlite3_exec(db_, sql.c_str(), nullptr, nullptr, &err) !=
      SQLITE_OK) {
    std::string msg = err != nullptr ? err : "unknown sqlite error";
    sqlite3_free(err);
    return Status::Fail(ErrorCode::kInternal, "SQL执行失败: " + msg);
  }
  return Status::Ok();
}

std::string Database::LastError() const {
  return db_ != nullptr ? sqlite3_errmsg(db_) : "database not open";
}

Id Database::LastInsertRowId() const {
  return static_cast<Id>(sqlite3_last_insert_rowid(db_));
}

int Database::Changes() const { return sqlite3_changes(db_); }

Database::Stmt::~Stmt() {
  if (stmt_ != nullptr) sqlite3_finalize(stmt_);
}

Database::Stmt::Stmt(Stmt&& other) noexcept
: stmt_(other.stmt_), db_(other.db_) {
  other.stmt_ = nullptr;
  other.db_ = nullptr;
}

Database::Stmt& Database::Stmt::operator=(Stmt&& other) noexcept {
  if (this != &other) {
    if (stmt_ != nullptr) sqlite3_finalize(stmt_);
    stmt_ = other.stmt_;
    db_ = other.db_;
    other.stmt_ = nullptr;
    other.db_ = nullptr;
  }
  return *this;
}

void Database::Stmt::BindInt(int index, std::int64_t v) {
  sqlite3_bind_int64(stmt_, index, v);
}

void Database::Stmt::BindText(int index, const std::string& v) {
  sqlite3_bind_text(stmt_, index, v.c_str(), -1, SQLITE_TRANSIENT);
}

void Database::Stmt::BindNull(int index) {
  sqlite3_bind_null(stmt_, index);
}

Database::Stmt::StepResult Database::Stmt::Step() {
  const int rc = sqlite3_step(stmt_);
  if (rc == SQLITE_ROW) return StepResult::kRow;
  if (rc == SQLITE_DONE) return StepResult::kDone;
  return StepResult::kError;
}

std::int64_t Database::Stmt::ColumnInt(int index) const {
  return sqlite3_column_int64(stmt_, index);
}

std::string Database::Stmt::ColumnText(int index) const {
  const unsigned char* p = sqlite3_column_text(stmt_, index);
  return p != nullptr ? reinterpret_cast<const char*>(p) : "";
}

void Database::Stmt::Reset() {
  sqlite3_reset(stmt_);
  sqlite3_clear_bindings(stmt_);
}

Status Database::Prepare(const std::string& sql, Stmt* out) {
  sqlite3_stmt* raw = nullptr;
  if (sqlite3_prepare_v2(db_, sql.c_str(), -1, &raw, nullptr) !=
      SQLITE_OK) {
    return Status::Fail(ErrorCode::kInternal,
                        "SQL预编译失败: " + LastError());
  }
  out->stmt_ = raw;
  out->db_ = db_;
  return Status::Ok();
}

Transaction::Transaction(Database* db) : db_(db), active_(false) {
  if (db_->Exec("BEGIN IMMEDIATE").ok()) active_ = true;
}

Transaction::~Transaction() {
  if (active_) db_->Exec("ROLLBACK");
}

Status Transaction::Commit() {
  if (!active_) {
    return Status::Fail(ErrorCode::kInternal, "事务未开启或已提交");
  }
  Status s = db_->Exec("COMMIT");
  if (s.ok()) active_ = false;
  return s;
}

Status InitSchema(Database* db) {
  const char* kSchema = R"SQL(
CREATE TABLE IF NOT EXISTS user(
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  username TEXT NOT NULL UNIQUE,
  password_hash TEXT NOT NULL,
  salt TEXT NOT NULL,
  role TEXT NOT NULL,
  ban_until INTEGER NOT NULL DEFAULT 0,
  ban_permanent INTEGER NOT NULL DEFAULT 0,
  publish_restricted INTEGER NOT NULL DEFAULT 0,
  reserve_blocked_until INTEGER NOT NULL DEFAULT 0,
  login_fail_count INTEGER NOT NULL DEFAULT 0,
  lock_until INTEGER NOT NULL DEFAULT 0
);
CREATE TABLE IF NOT EXISTS category(
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  name TEXT NOT NULL,
  parent_id INTEGER NOT NULL DEFAULT 0,
  enabled INTEGER NOT NULL DEFAULT 1,
  sort_order INTEGER NOT NULL DEFAULT 0
);
CREATE TABLE IF NOT EXISTS product(
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  seller_id INTEGER NOT NULL,
  category_id INTEGER NOT NULL,
  title TEXT NOT NULL,
  description TEXT NOT NULL DEFAULT '',
  price INTEGER NOT NULL,
  images TEXT NOT NULL DEFAULT '',
  status TEXT NOT NULL,
  version INTEGER NOT NULL DEFAULT 1,
  view_count INTEGER NOT NULL DEFAULT 0,
  created_at INTEGER NOT NULL,
  updated_at INTEGER NOT NULL
);
CREATE INDEX IF NOT EXISTS idx_product_status ON product(status);
CREATE INDEX IF NOT EXISTS idx_product_seller ON product(seller_id);
CREATE TABLE IF NOT EXISTS reservation(
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  product_id INTEGER NOT NULL,
  buyer_id INTEGER NOT NULL,
  price_at_reservation INTEGER NOT NULL,
  status TEXT NOT NULL,
  cancel_reason TEXT NOT NULL DEFAULT '',
  cancel_by TEXT NOT NULL DEFAULT 'NONE',
  created_at INTEGER NOT NULL,
  confirmed_at INTEGER NOT NULL DEFAULT 0,
  cancelled_at INTEGER NOT NULL DEFAULT 0,
  reminded_at INTEGER NOT NULL DEFAULT 0
);
-- 同一买家对同一商品仅一条有效预约（REQ-014 唯一约束，库级兜底）。
CREATE UNIQUE INDEX IF NOT EXISTS uq_resv_active
  ON reservation(buyer_id, product_id)
  WHERE status IN ('PENDING','CONFIRMED');
CREATE INDEX IF NOT EXISTS idx_resv_product
  ON reservation(product_id, status);
CREATE INDEX IF NOT EXISTS idx_resv_timeout
  ON reservation(status, created_at);
CREATE INDEX IF NOT EXISTS idx_resv_cancel_count
  ON reservation(buyer_id, cancel_by, cancelled_at);
CREATE TABLE IF NOT EXISTS trade(
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  reservation_id INTEGER NOT NULL UNIQUE,
  product_id INTEGER NOT NULL,
  buyer_id INTEGER NOT NULL,
  seller_id INTEGER NOT NULL,
  delivery_time INTEGER NOT NULL DEFAULT 0,
  delivery_place TEXT NOT NULL DEFAULT '',
  seller_confirmed_at INTEGER NOT NULL DEFAULT 0,
  buyer_confirmed_at INTEGER NOT NULL DEFAULT 0,
  status TEXT NOT NULL,
  receipt_reminded_at INTEGER NOT NULL DEFAULT 0
);
CREATE INDEX IF NOT EXISTS idx_trade_receipt_timeout
  ON trade(status, seller_confirmed_at);
CREATE TABLE IF NOT EXISTS evidence(
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  trade_id INTEGER NOT NULL,
  uploader_id INTEGER NOT NULL,
  file_url TEXT NOT NULL,
  description TEXT NOT NULL DEFAULT '',
  uploaded_at INTEGER NOT NULL
);
CREATE TABLE IF NOT EXISTS report(
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  reporter_id INTEGER NOT NULL,
  target_type TEXT NOT NULL,
  target_id INTEGER NOT NULL,
  reason TEXT NOT NULL,
  status TEXT NOT NULL,
  handler_id INTEGER NOT NULL DEFAULT 0,
  result TEXT NOT NULL DEFAULT '',
  created_at INTEGER NOT NULL
);
CREATE INDEX IF NOT EXISTS idx_report_status ON report(status);
CREATE TABLE IF NOT EXISTS penalty(
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  user_id INTEGER NOT NULL,
  type TEXT NOT NULL,
  reason TEXT NOT NULL,
  evidence_ref TEXT NOT NULL DEFAULT '',
  operator_id INTEGER NOT NULL,
  start_at INTEGER NOT NULL,
  end_at INTEGER NOT NULL DEFAULT 0
);
CREATE TABLE IF NOT EXISTS notification(
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  user_id INTEGER NOT NULL,
  type TEXT NOT NULL,
  content TEXT NOT NULL,
  related_type TEXT NOT NULL DEFAULT '',
  related_id INTEGER NOT NULL DEFAULT 0,
  is_read INTEGER NOT NULL DEFAULT 0,
  created_at INTEGER NOT NULL
);
CREATE INDEX IF NOT EXISTS idx_notif_user
  ON notification(user_id, is_read);
CREATE TABLE IF NOT EXISTS audit_log(
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  operator_id INTEGER NOT NULL DEFAULT 0,
  operator_type TEXT NOT NULL,
  action TEXT NOT NULL,
  target_type TEXT NOT NULL DEFAULT '',
  target_id INTEGER NOT NULL DEFAULT 0,
  result TEXT NOT NULL,
  detail TEXT NOT NULL DEFAULT '',
  created_at INTEGER NOT NULL
);
CREATE INDEX IF NOT EXISTS idx_audit_time ON audit_log(created_at);
)SQL";
  return db->Exec(kSchema);
}

std::string JoinImages(const std::vector<std::string>& images) {
  std::string out;
  for (size_t i = 0; i < images.size(); ++i) {
    if (i > 0) out += '\x1f';
    out += images[i];
  }
  return out;
}

std::vector<std::string> SplitImages(const std::string& joined) {
  std::vector<std::string> out;
  if (joined.empty()) return out;
  size_t start = 0;
  while (true) {
    const size_t pos = joined.find('\x1f', start);
    if (pos == std::string::npos) {
      out.push_back(joined.substr(start));
      break;
    }
    out.push_back(joined.substr(start, pos - start));
    start = pos + 1;
  }
  return out;
}

}  // namespace se
