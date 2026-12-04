// Copyright 2026 Yin Yue (241220076). All rights reserved.
// 用户与分类仓储：接口对应 UML 数据访问层 UserRepository，
// CategoryRepository 为实现期补充（ModerationService.manageCategory 需要）。
#ifndef SE_REPO_USER_REPOSITORY_H_
#define SE_REPO_USER_REPOSITORY_H_

#include <string>
#include <vector>

#include "se/core/database.h"
#include "se/core/result.h"
#include "se/domain/entities.h"

namespace se {

class UserRepository {
 public:
  virtual ~UserRepository() = default;
  virtual Result<User> FindById(Id id) = 0;
  virtual Result<User> FindByUsername(const std::string& username) = 0;
  virtual Result<Id> Insert(const User& user) = 0;
  virtual Status Update(const User& user) = 0;
  virtual Result<std::vector<User>> ListAll() = 0;
  virtual Result<int> Count() = 0;
};

class SqliteUserRepository : public UserRepository {
 public:
  explicit SqliteUserRepository(Database* db) : db_(db) {}
  Result<User> FindById(Id id) override;
  Result<User> FindByUsername(const std::string& username) override;
  Result<Id> Insert(const User& user) override;
  Status Update(const User& user) override;
  Result<std::vector<User>> ListAll() override;
  Result<int> Count() override;

 private:
  Database* db_;
};

class CategoryRepository {
 public:
  virtual ~CategoryRepository() = default;
  virtual Result<Category> FindById(Id id) = 0;
  virtual Result<std::vector<Category>> ListAll() = 0;
  virtual Result<Id> Insert(const Category& category) = 0;
  virtual Status Update(const Category& category) = 0;
  // 同名分类检查（排除自身 id，用于改名）。
  virtual Result<bool> ExistsName(const std::string& name,
                                  Id exclude_id) = 0;
};

class SqliteCategoryRepository : public CategoryRepository {
 public:
  explicit SqliteCategoryRepository(Database* db) : db_(db) {}
  Result<Category> FindById(Id id) override;
  Result<std::vector<Category>> ListAll() override;
  Result<Id> Insert(const Category& category) override;
  Status Update(const Category& category) override;
  Result<bool> ExistsName(const std::string& name,
                          Id exclude_id) override;

 private:
  Database* db_;
};

}  // namespace se

#endif  // SE_REPO_USER_REPOSITORY_H_
