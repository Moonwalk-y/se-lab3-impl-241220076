// Copyright 2026 Yin Yue (241220076). All rights reserved.
#include "se/repo/product_repository.h"

#include <string>
#include <utility>
#include <vector>

namespace se {
namespace {

const char* kProductCols =
"id, seller_id, category_id, title, description, price, images,"
" status, version, view_count, created_at, updated_at";

Product MapProduct(Database::Stmt* s) {
  Product p;
  p.id = s->ColumnInt(0);
  p.seller_id = s->ColumnInt(1);
  p.category_id = s->ColumnInt(2);
  p.title = s->ColumnText(3);
  p.description = s->ColumnText(4);
  p.price = s->ColumnInt(5);
  p.images = SplitImages(s->ColumnText(6));
  ParseProductStatus(s->ColumnText(7), &p.status);
  p.version = static_cast<int>(s->ColumnInt(8));
  p.view_count = static_cast<int>(s->ColumnInt(9));
  p.created_at = s->ColumnInt(10);
  p.updated_at = s->ColumnInt(11);
  return p;
}

std::vector<Product> CollectProducts(Database::Stmt* s) {
  std::vector<Product> out;
  while (s->Step() == Database::Stmt::StepResult::kRow) {
    out.push_back(MapProduct(s));
  }
  return out;
}

}  // namespace

Result<Product> SqliteProductRepository::FindById(Id id) {
  Database::Stmt s;
  Status st = db_->Prepare(
      std::string("SELECT ") + kProductCols +
          " FROM product WHERE id=?1",
      &s);
  if (!st.ok()) return Result<Product>::Fail(st.code, st.message);
  s.BindInt(1, id);
  auto r = s.Step();
  if (r == Database::Stmt::StepResult::kRow) {
    return Result<Product>::Ok(MapProduct(&s));
  }
  if (r == Database::Stmt::StepResult::kDone) {
    return Result<Product>::Fail(ErrorCode::kNotFound, "商品不存在");
  }
  return Result<Product>::Fail(ErrorCode::kInternal, db_->LastError());
}

Result<std::vector<Product>> SqliteProductRepository::FindByCriteria(
    const SearchCriteria& criteria,
    const std::vector<ProductStatus>& allowed_statuses,
    Id own_seller_id) {
  // 动态拼 WHERE：条件全部参数绑定，关键词 LIKE 不区分大小写。
  std::string sql = std::string("SELECT ") + kProductCols +
                    " FROM product WHERE 1=1";
  if (!allowed_statuses.empty() || own_seller_id != 0) {
    sql += " AND (";
    bool first = true;
    for (size_t i = 0; i < allowed_statuses.size(); ++i) {
      if (!first) sql += " OR ";
      sql += "status=?";
      first = false;
    }
    if (own_seller_id != 0) {
      if (!first) sql += " OR ";
      sql += "seller_id=?";
    }
    sql += ")";
  }
  if (!criteria.keyword.empty()) {
    sql += " AND (LOWER(title) LIKE ? OR LOWER(description) LIKE ?)";
  }
  if (criteria.category_id != 0) sql += " AND category_id=?";
  if (criteria.min_price >= 0) sql += " AND price>=?";
  if (criteria.max_price >= 0) sql += " AND price<=?";
  if (criteria.has_status) sql += " AND status=?";
  sql += " ORDER BY created_at DESC, id DESC";
  if (criteria.limit > 0) sql += " LIMIT ?";

  Database::Stmt s;
  Status st = db_->Prepare(sql, &s);
  if (!st.ok()) {
    return Result<std::vector<Product>>::Fail(st.code, st.message);
  }
  int bi = 1;
  for (const auto& status : allowed_statuses) {
    s.BindText(bi++, ToString(status));
  }
  if (own_seller_id != 0) s.BindInt(bi++, own_seller_id);
  if (!criteria.keyword.empty()) {
    const std::string like = "%" + ToLower(criteria.keyword) + "%";
    s.BindText(bi++, like);
    s.BindText(bi++, like);
  }
  if (criteria.category_id != 0) s.BindInt(bi++, criteria.category_id);
  if (criteria.min_price >= 0) s.BindInt(bi++, criteria.min_price);
  if (criteria.max_price >= 0) s.BindInt(bi++, criteria.max_price);
  if (criteria.has_status) s.BindText(bi++, ToString(criteria.status));
  if (criteria.limit > 0) s.BindInt(bi++, criteria.limit);
  std::vector<Product> out;
  auto r = s.Step();
  while (r == Database::Stmt::StepResult::kRow) {
    out.push_back(MapProduct(&s));
    r = s.Step();
  }
  if (r == Database::Stmt::StepResult::kError) {
    return Result<std::vector<Product>>::Fail(ErrorCode::kInternal,
                                              db_->LastError());
  }
  return Result<std::vector<Product>>::Ok(std::move(out));
}

Result<Id> SqliteProductRepository::Insert(const Product& product) {
  Database::Stmt s;
  Status st = db_->Prepare(
      "INSERT INTO product(seller_id, category_id, title, description,"
      " price, images, status, version, view_count, created_at,"
      " updated_at) VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11)",
      &s);
  if (!st.ok()) return Result<Id>::Fail(st.code, st.message);
  s.BindInt(1, product.seller_id);
  s.BindInt(2, product.category_id);
  s.BindText(3, product.title);
  s.BindText(4, product.description);
  s.BindInt(5, product.price);
  s.BindText(6, JoinImages(product.images));
  s.BindText(7, ToString(product.status));
  s.BindInt(8, product.version);
  s.BindInt(9, product.view_count);
  s.BindInt(10, product.created_at);
  s.BindInt(11, product.updated_at);
  if (s.Step() != Database::Stmt::StepResult::kDone) {
    return Result<Id>::Fail(ErrorCode::kInternal, db_->LastError());
  }
  return Result<Id>::Ok(db_->LastInsertRowId());
}

Status SqliteProductRepository::Update(const Product& product) {
  Database::Stmt s;
  Status st = db_->Prepare(
      "UPDATE product SET seller_id=?2, category_id=?3, title=?4,"
      " description=?5, price=?6, images=?7, status=?8, version=?9,"
      " view_count=?10, created_at=?11, updated_at=?12 WHERE id=?1",
      &s);
  if (!st.ok()) return st;
  s.BindInt(1, product.id);
  s.BindInt(2, product.seller_id);
  s.BindInt(3, product.category_id);
  s.BindText(4, product.title);
  s.BindText(5, product.description);
  s.BindInt(6, product.price);
  s.BindText(7, JoinImages(product.images));
  s.BindText(8, ToString(product.status));
  s.BindInt(9, product.version);
  s.BindInt(10, product.view_count);
  s.BindInt(11, product.created_at);
  s.BindInt(12, product.updated_at);
  if (s.Step() != Database::Stmt::StepResult::kDone) {
    return Status::Fail(ErrorCode::kInternal, db_->LastError());
  }
  return Status::Ok();
}

Status SqliteProductRepository::UpdateStatusGuarded(
    Id id, ProductStatus from, ProductStatus to, int expected_version,
    int new_version, Time now) {
  Database::Stmt s;
  Status st = db_->Prepare(
      "UPDATE product SET status=?2, version=?3, updated_at=?4"
      " WHERE id=?1 AND status=?5 AND version=?6",
      &s);
  if (!st.ok()) return st;
  s.BindInt(1, id);
  s.BindText(2, ToString(to));
  s.BindInt(3, new_version);
  s.BindInt(4, now);
  s.BindText(5, ToString(from));
  s.BindInt(6, expected_version);
  if (s.Step() != Database::Stmt::StepResult::kDone) {
    return Status::Fail(ErrorCode::kInternal, db_->LastError());
  }
  if (db_->Changes() == 0) {
    return Status::Fail(ErrorCode::kConflict,
                        "商品状态或版本已变化，请刷新后重试");
  }
  return Status::Ok();
}

Status SqliteProductRepository::IncrementViewCount(Id id) {
  Database::Stmt s;
  Status st = db_->Prepare(
      "UPDATE product SET view_count=view_count+1 WHERE id=?1", &s);
  if (!st.ok()) return st;
  s.BindInt(1, id);
  if (s.Step() != Database::Stmt::StepResult::kDone) {
    return Status::Fail(ErrorCode::kInternal, db_->LastError());
  }
  return Status::Ok();
}

Result<std::vector<Product>> SqliteProductRepository::ListBySeller(
    Id seller_id) {
  Database::Stmt s;
  Status st = db_->Prepare(std::string("SELECT ") + kProductCols +
                               " FROM product WHERE seller_id=?1"
                               " ORDER BY created_at DESC, id DESC",
                           &s);
  if (!st.ok()) {
    return Result<std::vector<Product>>::Fail(st.code, st.message);
  }
  s.BindInt(1, seller_id);
  return Result<std::vector<Product>>::Ok(CollectProducts(&s));
}

Result<std::vector<Product>> SqliteProductRepository::ListAll() {
  Database::Stmt s;
  Status st = db_->Prepare(std::string("SELECT ") + kProductCols +
                               " FROM product ORDER BY id",
                           &s);
  if (!st.ok()) {
    return Result<std::vector<Product>>::Fail(st.code, st.message);
  }
  return Result<std::vector<Product>>::Ok(CollectProducts(&s));
}

Result<int> SqliteProductRepository::CountByStatus(ProductStatus status) {
  Database::Stmt s;
  Status st = db_->Prepare(
      "SELECT COUNT(*) FROM product WHERE status=?1", &s);
  if (!st.ok()) return Result<int>::Fail(st.code, st.message);
  s.BindText(1, ToString(status));
  if (s.Step() != Database::Stmt::StepResult::kRow) {
    return Result<int>::Fail(ErrorCode::kInternal, db_->LastError());
  }
  return Result<int>::Ok(static_cast<int>(s.ColumnInt(0)));
}

}  // namespace se
