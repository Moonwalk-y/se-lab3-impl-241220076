// Copyright 2026 Yin Yue (241220076). All rights reserved.
// 交易服务（对应 UML TradeService）。
// REQ-011：48h收货提醒、7天未确认移交管理员（不自动完成）；
// REQ-012：纠纷复用举报(targetType=TRADE)，证据不强制。
#ifndef SE_SERVICES_TRADE_SERVICE_H_
#define SE_SERVICES_TRADE_SERVICE_H_

#include <string>
#include <vector>

#include "se/core/clock.h"
#include "se/core/database.h"
#include "se/core/result.h"
#include "se/domain/entities.h"
#include "se/domain/state_machine.h"
#include "se/repo/moderation_repository.h"
#include "se/repo/product_repository.h"
#include "se/repo/reservation_repository.h"
#include "se/repo/user_repository.h"
#include "se/services/support_service.h"

namespace se {

class TradeService {
 public:
  TradeService(Database* db, TradeRepository* trades,
               ReservationRepository* reservations,
               ProductRepository* products, UserRepository* users,
               ReportRepository* reports, EvidenceRepository* evidence,
               NotificationService* notifications, AuditLogService* audit,
               Clock* clock)
      : db_(db),
        trades_(trades),
        reservations_(reservations),
        products_(products),
        users_(users),
        reports_(reports),
        evidence_(evidence),
        notifications_(notifications),
        audit_(audit),
        clock_(clock) {}

  // 卖家确认交付：记录时间地点，进入待收货。
  Status ConfirmDelivery(Id seller_id, Id trade_id, Time delivery_time,
                         const std::string& place);
  // 买家确认收货：交易完成+预约完成+商品成交（写事务，幂等）。
  Status ConfirmReceipt(Id buyer_id, Id trade_id);
  // 发起纠纷：生成 TRADE 类型举报，交易进入 DISPUTED。
  Result<Id> RaiseDispute(Id actor_id, Id trade_id,
                          const std::string& reason);
  Status UploadEvidence(Id actor_id, Id trade_id,
                        const std::string& file_url,
                        const std::string& description);
  // 管理员裁决纠纷：complete=线下已完成→成交；否则取消回在售。
  Status AdminCloseTrade(Id admin_id, Id trade_id, bool complete,
                         const std::string& reason);
  // 定时任务：48h 未收货提醒买家（去重）。
  Result<int> RemindUnreceived();
  // 定时任务：7天未收货移交管理员（已有未结纠纷则跳过，幂等）。
  Result<int> HandoverToAdmin();
  Result<std::vector<Trade>> ListMine(Id actor_id);
  // 管理员全量交易列表。
  Result<std::vector<Trade>> ListAll(Id admin_id);
  Result<Trade> GetForParty(Id actor_id, Id trade_id);
  Result<std::vector<Evidence>> ListEvidence(Id actor_id, Id trade_id);

 private:
  Database* db_;
  TradeRepository* trades_;
  ReservationRepository* reservations_;
  ProductRepository* products_;
  UserRepository* users_;
  ReportRepository* reports_;
  EvidenceRepository* evidence_;
  NotificationService* notifications_;
  AuditLogService* audit_;
  Clock* clock_;
  ProductStateMachine product_state_machine_;
};

}  // namespace se

#endif  // SE_SERVICES_TRADE_SERVICE_H_
