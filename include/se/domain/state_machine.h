// Copyright 2026 Yin Yue (241220076). All rights reserved.
// 领域状态机：商品与预约的所有状态变更必须经此校验
// （UML 服务层类图约束：ProductService --> ProductStateMachine）。
// 迁移表逐条对照实验二状态图一/状态图二实现。
#ifndef SE_DOMAIN_STATE_MACHINE_H_
#define SE_DOMAIN_STATE_MACHINE_H_

#include <map>
#include <string>
#include <utility>

#include "se/core/result.h"
#include "se/domain/common.h"

namespace se {

// 商品状态机事件。
enum class ProductEvent {
  kSubmit,       // 提交审核（草稿/驳回 -> 待审核）
  kWithdraw,     // 卖家撤回审核
  kApprove,      // 管理员审核通过
  kReject,       // 管理员驳回
  kPublish,      // 卖家手动发布
  kEditKey,      // 修改关键信息 -> 重新审核
  kConfirm,      // 卖家确认一名买家 -> 已预约
  kCancelDeal,   // 已确认预约被取消 -> 回到在售
  kOffShelf,     // 卖家主动下架
  kRelist,       // 免审核重新上架（关键信息未变）
  kBan,          // 管理员违规下架
  kComplete,     // 双方确认完成 -> 已成交
};

std::string ToString(ProductEvent e);

class ProductStateMachine {
 public:
  ProductStateMachine();
  // 查询迁移是否允许；允许时 *out 写入目标状态。
  Status Transition(ProductStatus from, ProductEvent event,
                    ProductStatus* out) const;

 private:
  // key = (当前状态, 事件)，value = 目标状态。
  std::map<std::pair<ProductStatus, ProductEvent>, ProductStatus> allowed_;
};

// 预约状态机事件。
enum class ReservationEvent {
  kConfirm,     // 卖家确认（并发仅一人成功）
  kCancel,      // 买家/卖家取消
  kExpire,      // 72h超时自动失效
  kInvalidate,  // 其他买家被确认 -> 立即失效
  kComplete,    // 交易双方确认完成
};

std::string ToString(ReservationEvent e);

class ReservationStateMachine {
 public:
  ReservationStateMachine();
  Status Transition(ReservationStatus from, ReservationEvent event,
                    ReservationStatus* out) const;

 private:
  std::map<std::pair<ReservationStatus, ReservationEvent>,
           ReservationStatus> allowed_;
};

}  // namespace se

#endif  // SE_DOMAIN_STATE_MACHINE_H_
