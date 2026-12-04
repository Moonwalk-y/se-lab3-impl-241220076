// Copyright 2026 Yin Yue (241220076). All rights reserved.
// 商品仓储：接口对应 UML ProductRepository。
// findByIdForUpdate 的“行锁”语义在 SQLite 原型中由
// BEGIN IMMEDIATE 写事务 + 守卫更新（乐观锁 version）实现。
#ifndef SE_REPO_PRODUCT_REPOSITORY_H_
#define SE_REPO_PRODUCT_REPOSITORY_H_

#include <string>
#include <vector>

#include "se/core/database.h"
#include "se/core/result.h"
#include "se/domain/entities.h"

namespace se {

// 组合查询条件（REQ-006）。价格 -1 表示不限；limit 0 表示不限。
struct SearchCriteria {
  std::string keyword;
  Id category_id = 0;
  Money min_price = -1;
  Money max_price = -1;
  bool has_status = false;
  ProductStatus status = ProductStatus::kOnSale;
  int limit = 0;
};

class ProductRepository {
 public:
  virtual ~ProductRepository() = default;
  virtual Result<Product> FindById(Id id) = 0;
  // allowed_statuses：当前用户可见的状态集合（服务端过滤，REQ-006）。
  // own_seller_id：非0时，该卖家自己的商品不受可见状态限制。
  virtual Result<std::vector<Product>> FindByCriteria(
      const SearchCriteria& criteria,
      const std::vector<ProductStatus>& allowed_statuses,
      Id own_seller_id) = 0;
  virtual Result<Id> Insert(const Product& product) = 0;
  virtual Status Update(const Product& product) = 0;
  // 守卫更新：仅当 status==from 且 version==expected 时生效，
  // 否则返回 kConflict（并发确认仅一人成功，REQ-019）。
  virtual Status UpdateStatusGuarded(Id id, ProductStatus from,
                                     ProductStatus to, int expected_version,
                                     int new_version, Time now) = 0;
  virtual Status IncrementViewCount(Id id) = 0;
  virtual Result<std::vector<Product>> ListBySeller(Id seller_id) = 0;
  virtual Result<std::vector<Product>> ListAll() = 0;
  virtual Result<int> CountByStatus(ProductStatus status) = 0;
};

class SqliteProductRepository : public ProductRepository {
 public:
  explicit SqliteProductRepository(Database* db) : db_(db) {}
  Result<Product> FindById(Id id) override;
  Result<std::vector<Product>> FindByCriteria(
      const SearchCriteria& criteria,
      const std::vector<ProductStatus>& allowed_statuses,
      Id own_seller_id) override;
  Result<Id> Insert(const Product& product) override;
  Status Update(const Product& product) override;
  Status UpdateStatusGuarded(Id id, ProductStatus from, ProductStatus to,
                             int expected_version, int new_version,
                             Time now) override;
  Status IncrementViewCount(Id id) override;
  Result<std::vector<Product>> ListBySeller(Id seller_id) override;
  Result<std::vector<Product>> ListAll() override;
  Result<int> CountByStatus(ProductStatus status) override;

 private:
  Database* db_;
};

}  // namespace se

#endif  // SE_REPO_PRODUCT_REPOSITORY_H_
