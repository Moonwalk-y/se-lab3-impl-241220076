// Copyright 2026 Yin Yue (241220076). All rights reserved.
// SQLite 封装：连接、预编译语句、事务（RAII）。
// 对应组件图“数据访问层：仓储接口 + ORM实现”的底层设施。
// 并发策略：单连接 FULLMUTEX 串行化写入 + 业务层守卫更新（乐观锁）。
#ifndef SE_CORE_DATABASE_H_
#define SE_CORE_DATABASE_H_

#include <cstdint>
#include <string>
#include <vector>

#include "se/core/result.h"
#include "se/domain/common.h"

struct sqlite3;
struct sqlite3_stmt;

namespace se {

class Database {
 public:
  // path 为 ":memory:" 时使用内存库（测试用）。
  explicit Database(const std::string& path);
  ~Database();
  Database(const Database&) = delete;
  Database& operator=(const Database&) = delete;

  bool is_open() const { return db_ != nullptr; }
  Status Exec(const std::string& sql);
  std::string LastError() const;
  Id LastInsertRowId() const;
  // 最近一次 INSERT/UPDATE/DELETE 影响的行数（守卫更新判并发冲突）。
  int Changes() const;

  class Stmt {
   public:
    Stmt() = default;
    ~Stmt();
    Stmt(Stmt&& other) noexcept;
    Stmt& operator=(Stmt&& other) noexcept;
    Stmt(const Stmt&) = delete;
    Stmt& operator=(const Stmt&) = delete;

    // index 从 1 开始（SQLite 约定）。
    void BindInt(int index, std::int64_t v);
    void BindText(int index, const std::string& v);
    void BindNull(int index);

    enum class StepResult { kRow, kDone, kError };
    StepResult Step();
    std::int64_t ColumnInt(int index) const;
    std::string ColumnText(int index) const;
    void Reset();  // 重置以便重新绑定执行

   private:
    friend class Database;
    sqlite3_stmt* stmt_ = nullptr;
    sqlite3* db_ = nullptr;
  };

  Status Prepare(const std::string& sql, Stmt* out);

 private:
  sqlite3* db_ = nullptr;
};

// 写事务：构造即 BEGIN IMMEDIATE（拿写锁，防并发确认互踩），
// 析构时未 Commit 则自动回滚。不支持嵌套。
class Transaction {
 public:
  explicit Transaction(Database* db);
  ~Transaction();
  Transaction(const Transaction&) = delete;
  Transaction& operator=(const Transaction&) = delete;
  Status Commit();
  bool active() const { return active_; }

 private:
  Database* db_;
  bool active_;
};

// 建表与索引（幂等，IF NOT EXISTS）。
Status InitSchema(Database* db);

// 图片列表 <-> 单列存储（'\x1f' 分隔）。
std::string JoinImages(const std::vector<std::string>& images);
std::vector<std::string> SplitImages(const std::string& joined);

}  // namespace se

#endif  // SE_CORE_DATABASE_H_
