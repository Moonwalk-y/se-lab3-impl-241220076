// Copyright 2026 Yin Yue (241220076). All rights reserved.
// 定时任务调度器（对应 UML Scheduler / 组件图“定时任务调度器”）。
// 原型中由 CLI 命令手动触发（生产环境可挂系统计划任务），
// 所有扫描幂等：重复执行不会重复处理（REQ-010/011）。
#ifndef SE_SERVICES_SCHEDULER_H_
#define SE_SERVICES_SCHEDULER_H_

#include "se/core/clock.h"
#include "se/services/moderation_service.h"
#include "se/services/reservation_service.h"
#include "se/services/support_service.h"
#include "se/services/trade_service.h"

namespace se {

struct SchedulerReport {
  int reservations_reminded = 0;   // 24h 未确认提醒
  int reservations_expired = 0;    // 72h 自动失效
  int receipts_reminded = 0;       // 48h 收货提醒
  int trades_handed_over = 0;      // 7天移交管理员
  int users_restored = 0;          // 处罚到期恢复
};

class Scheduler {
 public:
  Scheduler(ReservationService* reservations, TradeService* trades,
            ModerationService* moderation, AuditLogService* audit,
            Clock* clock)
      : reservations_(reservations),
        trades_(trades),
        moderation_(moderation),
        audit_(audit),
        clock_(clock) {}

  // 依次执行全部扫描；单项失败不阻断其余项。
  SchedulerReport RunAll();

 private:
  ReservationService* reservations_;
  TradeService* trades_;
  ModerationService* moderation_;
  AuditLogService* audit_;
  Clock* clock_;
};

}  // namespace se

#endif  // SE_SERVICES_SCHEDULER_H_
