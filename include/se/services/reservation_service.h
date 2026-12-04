// Copyright 2026 Yin Yue (241220076). All rights reserved.
// 预约服务（对应 UML ReservationService）。
// REQ-007 价格快照/版本校验；REQ-008 取消与滚动24h限制；
// REQ-009 并发确认仅一人成功；REQ-010 24h提醒/72h失效（幂等）。
#ifndef SE_SERVICES_RESERVATION_SERVICE_H_
#define SE_SERVICES_RESERVATION_SERVICE_H_

#include <string>
#include <vector>

#include "se/core/clock.h"
#include "se/core/database.h"
#include "se/core/result.h"
#include "se/domain/entities.h"
#include "se/domain/state_machine.h"
#include "se/repo/product_repository.h"
#include "se/repo/reservation_repository.h"
#include "se/repo/user_repository.h"
#include "se/services/support_service.h"

namespace se {

class ReservationService {
 public:
  ReservationService(Database* db, ReservationRepository* reservations,
                     ProductRepository* products, UserRepository* users,
                     TradeRepository* trades,
                     NotificationService* notifications,
                     AuditLogService* audit, Clock* clock)
      : db_(db),
        reservations_(reservations),
        products_(products),
        users_(users),
        trades_(trades),
        notifications_(notifications),
        audit_(audit),
        clock_(clock) {}

  // 创建预约：校验在售/非本人/无重复/未被限制/版本一致。
  // expected_version=0 表示跳过版本校验（内部调用/测试用）。
  Result<Id> Create(Id buyer_id, Id product_id, int expected_version);
  // 取消：买家或卖家；确认后取消买家必填原因；计入滚动24h限制。
  Status Cancel(Id actor_id, Id reservation_id,
                const std::string& reason);
  // 卖家确认：写事务内商品 ON_SALE→RESERVED，其余 PENDING 立即失效。
  Status ConfirmBySeller(Id seller_id, Id reservation_id);
  // 定时任务：72h 未确认失效（仅处理仍 PENDING，幂等）。
  Result<int> ExpireTimeoutReservations();
  // 定时任务：24h 未确认提醒卖家（reminded_at 去重）。
  Result<int> RemindUnconfirmed();
  Result<std::vector<Reservation>> ListMine(Id actor_id);
  // 卖家视角：自己收到的全部预约。
  Result<std::vector<Reservation>> ListForSeller(Id seller_id);
  Result<std::vector<Reservation>> ListForProduct(Id actor_id,
                                                  Id product_id);

 private:
  // 取消后检查滚动24h次数，达到3次暂停预约权限24h（REQ-008）。
  Status CheckCancelLimit(const User& buyer);
  // 预约状态机校验 + 守卫更新（幂等/并发安全）。
  Status GuardTransition(Reservation* r, ReservationEvent event);

  Database* db_;
  ReservationRepository* reservations_;
  ProductRepository* products_;
  UserRepository* users_;
  TradeRepository* trades_;
  NotificationService* notifications_;
  AuditLogService* audit_;
  Clock* clock_;
  ReservationStateMachine state_machine_;
  ProductStateMachine product_state_machine_;
};

}  // namespace se

#endif  // SE_SERVICES_RESERVATION_SERVICE_H_
