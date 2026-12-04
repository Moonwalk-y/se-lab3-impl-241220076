// Copyright 2026 Yin Yue (241220076). All rights reserved.
#include "se/services/product_service.h"

#include <string>
#include <utility>
#include <vector>

#include "se/services/auth_service.h"

namespace se {
namespace {

constexpr size_t kTitleMaxBytes = 150;   // 约50个汉字
constexpr size_t kDescMaxBytes = 2000;
constexpr size_t kImagesMax = 5;
constexpr Money kPriceMax = 100000000000;  // 10亿元（分）

bool KeyInfoChanged(const Product& p, const ProductForm& f) {
  return p.title != f.title || p.description != f.description ||
         p.price != f.price || p.category_id != f.category_id;
}

}  // namespace

Result<User> ProductService::LoadActor(Id actor_id) {
  return users_->FindById(actor_id);
}

Result<Product> ProductService::LoadOwned(Id actor_id, Id product_id) {
  Result<Product> r = products_->FindById(product_id);
  if (!r.ok()) return r;
  if (r.value.seller_id != actor_id) {
    return Result<Product>::Fail(ErrorCode::kPermissionDenied,
                                 "只能操作自己发布的商品");
  }
  return r;
}

Status ProductService::ValidateForm(const ProductForm& form) {
  if (form.title.empty() || form.title.size() > kTitleMaxBytes) {
    return Status::Fail(ErrorCode::kInvalidInput,
                        "标题必填且不超过50字");
  }
  if (form.description.size() > kDescMaxBytes) {
    return Status::Fail(ErrorCode::kInvalidInput, "描述过长");
  }
  if (form.price <= 0 || form.price > kPriceMax) {
    return Status::Fail(ErrorCode::kInvalidInput, "价格必须为正数");
  }
  if (form.images.size() > kImagesMax) {
    return Status::Fail(ErrorCode::kInvalidInput, "图片最多5张");
  }
  Result<Category> c = categories_->FindById(form.category_id);
  if (!c.ok()) {
    return Status::Fail(ErrorCode::kInvalidInput, "分类不存在");
  }
  if (!c.value.enabled) {
    return Status::Fail(ErrorCode::kInvalidInput, "分类已停用");
  }
  return Status::Ok();
}

Status ProductService::Transition(Product* product, ProductEvent event) {
  ProductStatus to = product->status;
  Status s = state_machine_.Transition(product->status, event, &to);
  if (!s.ok()) return s;
  const Time now = clock_->Now();
  s = products_->UpdateStatusGuarded(product->id, product->status, to,
                                     product->version, product->version + 1,
                                     now);
  if (!s.ok()) return s;
  product->status = to;
  product->version += 1;
  product->updated_at = now;
  return Status::Ok();
}

Status ProductService::CancelActiveReservations(
    const Product& product, const std::string& reason) {
  Result<std::vector<Reservation>> list =
      reservations_->ListByProduct(product.id);
  if (!list.ok()) return list.status;
  const Time now = clock_->Now();
  for (Reservation r : list.value) {
    if (!r.IsActive()) continue;
    const bool was_confirmed = r.status == ReservationStatus::kConfirmed;
    Status s = reservations_->UpdateStatusGuarded(
        r.id, r.status, ReservationStatus::kCancelled);
    if (!s.ok()) continue;  // 已被并发处理，幂等跳过
    r.status = ReservationStatus::kCancelled;
    r.cancel_reason = reason;
    r.cancel_by = CancelBy::kSystem;
    r.cancelled_at = now;
    reservations_->Update(r);
    if (was_confirmed) {
      // 已确认预约被取消时，对应交易同步进入终态（实现期补充）。
      Result<Trade> t = trades_->FindByReservationId(r.id);
      if (t.ok() && t.value.status != TradeStatus::kCompleted &&
          t.value.status != TradeStatus::kCancelled) {
        Trade trade = t.value;
        trade.status = TradeStatus::kCancelled;
        trades_->Update(trade);
      }
    }
    notifications_->Send(
        r.buyer_id, "RESERVATION_CANCELLED",
        "您的预约已被取消：" + reason + "（商品#" +
            std::to_string(product.id) + "）",
        "PRODUCT", product.id);
  }
  return Status::Ok();
}

Result<Id> ProductService::SaveDraft(Id actor_id, const ProductForm& form,
                                     Id product_id) {
  Result<User> actor = LoadActor(actor_id);
  if (!actor.ok()) return Result<Id>::Fail(actor.status.code,
                                           actor.status.message);
  if (actor.value.role == Role::kAdmin) {
    return Result<Id>::Fail(ErrorCode::kPermissionDenied,
                            "管理员不参与商品发布");
  }
  if (!actor.value.CanPublish(clock_->Now())) {
    return Result<Id>::Fail(ErrorCode::kBlocked,
                            "账号被封禁或限制发布，无法保存草稿");
  }
  Status v = ValidateForm(form);
  if (!v.ok()) return Result<Id>::Fail(v.code, v.message);
  const Time now = clock_->Now();
  Product p;
  if (product_id != 0) {
    Result<Product> owned = LoadOwned(actor_id, product_id);
    if (!owned.ok()) return Result<Id>::Fail(owned.status.code,
                                             owned.status.message);
    p = owned.value;
    if (p.status != ProductStatus::kDraft &&
        p.status != ProductStatus::kRejected) {
      return Result<Id>::Fail(ErrorCode::kStateInvalid,
                              "仅草稿/被驳回商品可在此保存");
    }
  } else {
    p.seller_id = actor_id;
    p.status = ProductStatus::kDraft;
    p.version = 1;
    p.created_at = now;
  }
  p.title = form.title;
  p.description = form.description;
  p.category_id = form.category_id;
  p.price = form.price;
  p.images = form.images;
  p.updated_at = now;
  if (product_id != 0) {
    p.version += 1;
    Status s = products_->Update(p);
    if (!s.ok()) return Result<Id>::Fail(s.code, s.message);
    audit_->LogUser(actor_id, "SAVE_DRAFT", "PRODUCT", p.id,
                    OpResult::kSuccess, "");
    return Result<Id>::Ok(p.id);
  }
  Result<Id> id = products_->Insert(p);
  if (!id.ok()) return id;
  audit_->LogUser(actor_id, "SAVE_DRAFT", "PRODUCT", id.value,
                  OpResult::kSuccess, "新建草稿");
  return id;
}

Status ProductService::SubmitForReview(Id actor_id, Id product_id) {
  Result<User> actor = LoadActor(actor_id);
  if (!actor.ok()) return actor.status;
  const Time now = clock_->Now();
  if (!actor.value.CanPublish(now)) {
    audit_->LogUser(actor_id, "SUBMIT_REVIEW", "PRODUCT", product_id,
                    OpResult::kFailure, "发布权限受限");
    return Status::Fail(ErrorCode::kBlocked,
                        "账号被封禁或限制发布，无法提交审核");
  }
  Result<Product> owned = LoadOwned(actor_id, product_id);
  if (!owned.ok()) return owned.status;
  Product p = owned.value;
  if (p.status == ProductStatus::kPendingReview) {
    // 重复提交不生成新商品/新审核单（REQ-003）。
    return Status::Fail(ErrorCode::kStateInvalid,
                        "商品已在审核中，请勿重复提交");
  }
  Status v = ValidateForm(ProductForm{p.title, p.description,
                                      p.category_id, p.price, p.images});
  if (!v.ok()) return v;
  Status s = Transition(&p, ProductEvent::kSubmit);
  if (!s.ok()) {
    audit_->LogUser(actor_id, "SUBMIT_REVIEW", "PRODUCT", product_id,
                    OpResult::kFailure, s.message);
    return s;
  }
  audit_->LogUser(actor_id, "SUBMIT_REVIEW", "PRODUCT", product_id,
                  OpResult::kSuccess, "");
  return Status::Ok();
}

Status ProductService::WithdrawReview(Id actor_id, Id product_id) {
  Result<Product> owned = LoadOwned(actor_id, product_id);
  if (!owned.ok()) return owned.status;
  Product p = owned.value;
  Status s = Transition(&p, ProductEvent::kWithdraw);
  if (!s.ok()) return s;
  audit_->LogUser(actor_id, "WITHDRAW_REVIEW", "PRODUCT", product_id,
                  OpResult::kSuccess, "");
  return Status::Ok();
}

Status ProductService::Review(Id admin_id, Id product_id, bool pass,
                              const std::string& reason) {
  Result<User> admin = LoadActor(admin_id);
  if (!admin.ok()) return admin.status;
  Status perm = RequireAdminRole(admin.value);
  if (!perm.ok()) return perm;
  if (!pass && reason.empty()) {
    return Status::Fail(ErrorCode::kInvalidInput, "驳回必须填写原因");
  }
  Result<Product> r = products_->FindById(product_id);
  if (!r.ok()) return r.status;
  Product p = r.value;
  Status s = Transition(&p, pass ? ProductEvent::kApprove
                                 : ProductEvent::kReject);
  if (!s.ok()) return s;
  const std::string content =
      pass ? "商品《" + p.title + "》审核通过，请手动发布上架"
           : "商品《" + p.title + "》审核被驳回，原因：" + reason;
  notifications_->Send(p.seller_id, "REVIEW_RESULT", content, "PRODUCT",
                       p.id);
  audit_->LogUser(admin_id, "REVIEW", "PRODUCT", product_id,
                  OpResult::kSuccess,
                  pass ? "通过" : "驳回:" + reason);
  return Status::Ok();
}

Status ProductService::Publish(Id actor_id, Id product_id) {
  Result<User> actor = LoadActor(actor_id);
  if (!actor.ok()) return actor.status;
  if (!actor.value.CanPublish(clock_->Now())) {
    return Status::Fail(ErrorCode::kBlocked,
                        "账号被封禁或限制发布，无法上架");
  }
  Result<Product> owned = LoadOwned(actor_id, product_id);
  if (!owned.ok()) return owned.status;
  Product p = owned.value;
  Status s = Transition(&p, ProductEvent::kPublish);
  if (!s.ok()) return s;
  audit_->LogUser(actor_id, "PUBLISH", "PRODUCT", product_id,
                  OpResult::kSuccess, "");
  return Status::Ok();
}

Status ProductService::Update(Id actor_id, Id product_id,
                              const ProductForm& form) {
  Result<Product> owned = LoadOwned(actor_id, product_id);
  if (!owned.ok()) return owned.status;
  Product p = owned.value;
  Status v = ValidateForm(form);
  if (!v.ok()) return v;
  const bool key_changed = KeyInfoChanged(p, form);
  const ProductStatus from = p.status;
  switch (from) {
    case ProductStatus::kDraft:
    case ProductStatus::kRejected:
      break;  // 草稿/驳回：直接改，状态不变
    case ProductStatus::kApproved:
    case ProductStatus::kOnSale:
    case ProductStatus::kOffShelf:
      break;  // 下面按关键信息是否变化决定迁移
    default:
      return Status::Fail(ErrorCode::kStateInvalid,
                          "当前状态不可修改（待审核/已预约/违规/已成交）");
  }
  const Time now = clock_->Now();
  p.title = form.title;
  p.description = form.description;
  p.category_id = form.category_id;
  p.price = form.price;
  p.images = form.images;
  p.updated_at = now;

  // 注意：版本号由 Transition 内的守卫更新负责递增，
  // 此处不可提前 +1，否则 expected_version 与库中不一致恒冲突。
  bool transitioned = false;
  if (from == ProductStatus::kOnSale && key_changed) {
    // 设计假设①：在售商品改关键信息 → 暂时下架并重新审核。
    Status s = Transition(&p, ProductEvent::kEditKey);
    if (!s.ok()) return s;
    CancelActiveReservations(p, "商品关键信息修改，重新审核");
    transitioned = true;
  } else if (from == ProductStatus::kApproved && key_changed) {
    Status s = Transition(&p, ProductEvent::kEditKey);
    if (!s.ok()) return s;
    transitioned = true;
  } else if (from == ProductStatus::kOffShelf) {
    // 设计假设③：关键信息未变 → 免审核回到待发布；变了 → 重新审核。
    Status s = Transition(&p, key_changed ? ProductEvent::kEditKey
                                          : ProductEvent::kRelist);
    if (!s.ok()) return s;
    transitioned = true;
  }
  if (!transitioned) {
    p.version += 1;
  }
  Status s = products_->Update(p);
  if (!s.ok()) return s;
  audit_->LogUser(actor_id, "UPDATE_PRODUCT", "PRODUCT", product_id,
                  OpResult::kSuccess,
                  key_changed ? "关键信息变更" : "非关键信息变更");
  return Status::Ok();
}

Status ProductService::OffShelf(Id actor_id, Id product_id) {
  Result<Product> owned = LoadOwned(actor_id, product_id);
  if (!owned.ok()) return owned.status;
  Product p = owned.value;
  Status s = Transition(&p, ProductEvent::kOffShelf);
  if (!s.ok()) return s;
  CancelActiveReservations(p, "卖家下架商品");
  audit_->LogUser(actor_id, "OFF_SHELF", "PRODUCT", product_id,
                  OpResult::kSuccess, "");
  return Status::Ok();
}

Status ProductService::BanProduct(Id admin_id, Id product_id,
                                  const std::string& reason) {
  Result<User> admin = LoadActor(admin_id);
  if (!admin.ok()) return admin.status;
  Status perm = RequireAdminRole(admin.value);
  if (!perm.ok()) return perm;
  if (reason.empty()) {
    return Status::Fail(ErrorCode::kInvalidInput, "违规下架必须填写原因");
  }
  Result<Product> r = products_->FindById(product_id);
  if (!r.ok()) return r.status;
  Product p = r.value;
  Status s = Transition(&p, ProductEvent::kBan);
  if (!s.ok()) return s;
  CancelActiveReservations(p, "商品违规下架：" + reason);
  notifications_->Send(p.seller_id, "PRODUCT_BANNED",
                       "商品《" + p.title + "》被管理员违规下架：" + reason,
                       "PRODUCT", p.id);
  audit_->LogUser(admin_id, "BAN_PRODUCT", "PRODUCT", product_id,
                  OpResult::kSuccess, reason);
  return Status::Ok();
}

Status ProductService::CheckVersion(Id product_id, int expected_version) {
  Result<Product> r = products_->FindById(product_id);
  if (!r.ok()) return r.status;
  if (r.value.version != expected_version) {
    return Status::Fail(ErrorCode::kVersionStale,
                        "商品信息已更新，请刷新后重试");
  }
  return Status::Ok();
}

Result<Product> ProductService::GetForView(Id actor_id, Id product_id) {
  Result<User> actor = LoadActor(actor_id);
  if (!actor.ok()) return Result<Product>::Fail(actor.status.code,
                                                actor.status.message);
  Result<Product> r = products_->FindById(product_id);
  if (!r.ok()) return r;
  const Product& p = r.value;
  const bool is_admin = actor.value.role == Role::kAdmin;
  const bool is_owner = p.seller_id == actor_id;
  if (!is_admin && !is_owner && !p.IsVisibleToBuyer()) {
    return Result<Product>::Fail(ErrorCode::kNotFound,
                                 "商品不存在或当前不可见");
  }
  if (!is_owner && p.IsVisibleToBuyer()) {
    products_->IncrementViewCount(product_id);
  }
  return r;
}

Result<std::vector<Product>> ProductService::ListMine(Id actor_id) {
  return products_->ListBySeller(actor_id);
}

Result<std::vector<Product>> ProductService::ListForReview(Id admin_id) {
  Result<User> admin = users_->FindById(admin_id);
  if (!admin.ok()) {
    return Result<std::vector<Product>>::Fail(admin.status.code,
                                              admin.status.message);
  }
  Status perm = RequireAdminRole(admin.value);
  if (!perm.ok()) {
    return Result<std::vector<Product>>::Fail(perm.code, perm.message);
  }
  SearchCriteria criteria;
  criteria.has_status = true;
  criteria.status = ProductStatus::kPendingReview;
  return products_->FindByCriteria(
      criteria, {ProductStatus::kPendingReview}, 0);
}

Result<std::vector<Product>> SearchService::Search(
    Id actor_id, const SearchCriteria& criteria) {
  Result<User> actor = users_->FindById(actor_id);
  if (!actor.ok()) {
    return Result<std::vector<Product>>::Fail(actor.status.code,
                                              actor.status.message);
  }
  if (criteria.min_price >= 0 && criteria.max_price >= 0 &&
      criteria.min_price > criteria.max_price) {
    return Result<std::vector<Product>>::Fail(
        ErrorCode::kInvalidInput, "价格下限不能大于上限");
  }
  std::vector<ProductStatus> allowed;
  Id own_seller_id = 0;
  if (actor.value.role != Role::kAdmin) {
    allowed = {ProductStatus::kOnSale, ProductStatus::kReserved,
               ProductStatus::kSold};
    if (actor.value.role == Role::kSeller) {
      own_seller_id = actor_id;  // 卖家自己的商品全状态可见
    }
  }
  return products_->FindByCriteria(criteria, allowed, own_seller_id);
}

}  // namespace se
