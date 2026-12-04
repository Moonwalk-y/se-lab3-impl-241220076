// Copyright 2026 Yin Yue (241220076). All rights reserved.
// 领域实体：与 UML 领域模型类图一一对应（10 个实体）。
// 字段命名从 UML 的 camelCase 转为 Google C++ 风格的 snake_case。
#ifndef SE_DOMAIN_ENTITIES_H_
#define SE_DOMAIN_ENTITIES_H_

#include <string>
#include <vector>

#include "se/domain/common.h"

namespace se {

// 用户（REQ-001/002/008/013/018）。
struct User {
  Id id = 0;
  std::string username;
  std::string password_hash;  // 带盐单向哈希（SHA-256 迭代）
  std::string salt;
  Role role = Role::kBuyer;
  Time ban_until = 0;          // 封禁截止；0=无
  bool ban_permanent = false;  // 永久封禁标记
  bool publish_restricted = false;
  Time reserve_blocked_until = 0;  // 恶意取消限制截止
  int login_fail_count = 0;
  Time lock_until = 0;  // 连续输错5次锁定15分钟

  bool IsBanned(Time now) const {
    return ban_permanent || (ban_until > 0 && now < ban_until);
  }
  bool CanPublish(Time now) const {
    return !IsBanned(now) && !publish_restricted;
  }
  bool CanReserve(Time now) const {
    return !IsBanned(now) &&
           (reserve_blocked_until == 0 || now >= reserve_blocked_until);
  }
};

// 商品分类（REQ-013，管理员管理）。
struct Category {
  Id id = 0;
  std::string name;
  Id parent_id = 0;  // 0=顶级分类
  bool enabled = true;
  int sort_order = 0;
};

// 商品发布/修改表单（SaveDraft/Update 的输入）。
struct ProductForm {
  std::string title;
  std::string description;
  Id category_id = 0;
  Money price = 0;
  std::vector<std::string> images;  // 图片路径/URL 列表
};

// 商品（REQ-003/004/005/006/007）。
struct Product {
  Id id = 0;
  Id seller_id = 0;
  Id category_id = 0;
  std::string title;
  std::string description;
  Money price = 0;
  std::vector<std::string> images;
  ProductStatus status = ProductStatus::kDraft;
  int version = 1;  // 乐观锁：旧页面/并发请求校验（REQ-007/019）
  int view_count = 0;
  Time created_at = 0;
  Time updated_at = 0;

  // 买家仅可见 在售/已预约/已成交（甲方确认的可见性规则）。
  bool IsVisibleToBuyer() const {
    return status == ProductStatus::kOnSale ||
           status == ProductStatus::kReserved ||
           status == ProductStatus::kSold;
  }
};

// 预约（REQ-007/008/009/010）。
// 唯一约束：同一买家对同一商品只能有一条有效预约(PENDING/CONFIRMED)。
struct Reservation {
  Id id = 0;
  Id product_id = 0;
  Id buyer_id = 0;
  Money price_at_reservation = 0;  // 预约时价格快照
  ReservationStatus status = ReservationStatus::kPending;
  std::string cancel_reason;  // 确认后取消必填
  CancelBy cancel_by = CancelBy::kNone;
  Time created_at = 0;
  Time confirmed_at = 0;
  Time cancelled_at = 0;
  Time reminded_at = 0;  // 24h提醒去重标记（实现期补充字段）

  bool IsActive() const {
    return status == ReservationStatus::kPending ||
           status == ReservationStatus::kConfirmed;
  }
};

// 交易（REQ-011/012）。1条确认预约 -> 1笔交易（reservation_id 唯一）。
// 线下付款，系统只做双方确认与记录，不处理支付。
struct Trade {
  Id id = 0;
  Id reservation_id = 0;
  Id product_id = 0;
  Id buyer_id = 0;
  Id seller_id = 0;
  Time delivery_time = 0;  // 实际交付时间
  std::string delivery_place;
  Time seller_confirmed_at = 0;
  Time buyer_confirmed_at = 0;
  TradeStatus status = TradeStatus::kPendingDelivery;
  Time receipt_reminded_at = 0;  // 48h收货提醒去重标记（补充字段）
};

// 纠纷证据（REQ-012，不强制上传）。
struct Evidence {
  Id id = 0;
  Id trade_id = 0;
  Id uploader_id = 0;
  std::string file_url;
  std::string description;
  Time uploaded_at = 0;
};

// 举报/纠纷申请（REQ-012/013，纠纷复用 targetType=kTrade）。
struct Report {
  Id id = 0;
  Id reporter_id = 0;
  TargetType target_type = TargetType::kProduct;
  Id target_id = 0;
  std::string reason;
  ReportStatus status = ReportStatus::kPending;
  Id handler_id = 0;
  std::string result;
  Time created_at = 0;  // 实现期补充：按时间查询需要
};

// 处罚记录（REQ-013，所有处罚须有原因和证据）。
struct Penalty {
  Id id = 0;
  Id user_id = 0;
  PenaltyType type = PenaltyType::kWarning;
  std::string reason;
  std::string evidence_ref;
  Id operator_id = 0;
  Time start_at = 0;
  Time end_at = 0;  // 永久封禁为0（配合 ban_permanent）
};

// 站内通知。
struct Notification {
  Id id = 0;
  Id user_id = 0;
  std::string type;
  std::string content;
  std::string related_type;
  Id related_id = 0;
  bool is_read = false;
  Time created_at = 0;
};

// 审计日志（REQ-015，横切关注点：成功/失败/系统自动操作统一留痕）。
struct AuditLog {
  Id id = 0;
  Id operator_id = 0;  // 系统自动操作为0
  OperatorType operator_type = OperatorType::kUser;
  std::string action;
  std::string target_type;
  Id target_id = 0;
  OpResult result = OpResult::kSuccess;
  std::string detail;
  Time created_at = 0;
};

}  // namespace se

#endif  // SE_DOMAIN_ENTITIES_H_
