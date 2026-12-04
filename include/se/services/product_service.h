// Copyright 2026 Yin Yue (241220076). All rights reserved.
// 商品服务 + 搜索服务（对应 UML ProductService / SearchService）。
// 所有状态变更必须经 ProductStateMachine（UML 约束）。
#ifndef SE_SERVICES_PRODUCT_SERVICE_H_
#define SE_SERVICES_PRODUCT_SERVICE_H_

#include <string>
#include <vector>

#include "se/core/clock.h"
#include "se/core/result.h"
#include "se/domain/entities.h"
#include "se/domain/state_machine.h"
#include "se/repo/product_repository.h"
#include "se/repo/reservation_repository.h"
#include "se/repo/user_repository.h"
#include "se/services/support_service.h"

namespace se {

class ProductService {
 public:
  ProductService(ProductRepository* products, CategoryRepository* categories,
                 UserRepository* users, ReservationRepository* reservations,
                 TradeRepository* trades, NotificationService* notifications,
                 AuditLogService* audit, Clock* clock)
      : products_(products),
        categories_(categories),
        users_(users),
        reservations_(reservations),
        trades_(trades),
        notifications_(notifications),
        audit_(audit),
        clock_(clock) {}

  // 保存草稿：product_id=0 新建；否则仅 DRAFT/REJECTED 可编辑。
  Result<Id> SaveDraft(Id actor_id, const ProductForm& form,
                       Id product_id = 0);
  Status SubmitForReview(Id actor_id, Id product_id);
  Status WithdrawReview(Id actor_id, Id product_id);
  // 管理员审核：驳回必须附原因。
  Status Review(Id admin_id, Id product_id, bool pass,
                const std::string& reason);
  // 审核通过后卖家手动发布（不自动上架，REQ-004）。
  Status Publish(Id actor_id, Id product_id);
  // 修改：关键信息(标题/描述/价格/分类)变更触发重新审核。
  Status Update(Id actor_id, Id product_id, const ProductForm& form);
  // 下架：通知买家并取消其有效预约。
  Status OffShelf(Id actor_id, Id product_id);
  Status BanProduct(Id admin_id, Id product_id, const std::string& reason);
  // 旧页面校验（REQ-007/019）。
  Status CheckVersion(Id product_id, int expected_version);
  // 按角色过滤可见性；非卖家浏览计入浏览量。
  Result<Product> GetForView(Id actor_id, Id product_id);
  Result<std::vector<Product>> ListMine(Id actor_id);
  // 管理员待审核列表。
  Result<std::vector<Product>> ListForReview(Id admin_id);

 private:
  Result<User> LoadActor(Id actor_id);
  Result<Product> LoadOwned(Id actor_id, Id product_id);
  Status ValidateForm(const ProductForm& form);
  // 状态机迁移 + 守卫更新（version+1），成功后同步内存对象。
  Status Transition(Product* product, ProductEvent event);
  // 下架/违规/重新审核时清理有效预约并通知买家。
  Status CancelActiveReservations(const Product& product,
                                  const std::string& reason);

  ProductRepository* products_;
  CategoryRepository* categories_;
  UserRepository* users_;
  ReservationRepository* reservations_;
  TradeRepository* trades_;
  NotificationService* notifications_;
  AuditLogService* audit_;
  Clock* clock_;
  ProductStateMachine state_machine_;
};

class SearchService {
 public:
  SearchService(ProductRepository* products, UserRepository* users)
      : products_(products), users_(users) {}

  // 服务端按角色过滤可见状态（REQ-006）；价格区间非法时提示。
  Result<std::vector<Product>> Search(Id actor_id,
                                      const SearchCriteria& criteria);

 private:
  ProductRepository* products_;
  UserRepository* users_;
};

}  // namespace se

#endif  // SE_SERVICES_PRODUCT_SERVICE_H_
