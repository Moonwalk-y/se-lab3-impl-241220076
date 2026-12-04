// Copyright 2026 Yin Yue (241220076). All rights reserved.
#include "se/services/scheduler.h"

namespace se {

SchedulerReport Scheduler::RunAll() {
  SchedulerReport report;
  Result<int> r1 = reservations_->RemindUnconfirmed();
  if (r1.ok()) report.reservations_reminded = r1.value;
  Result<int> r2 = reservations_->ExpireTimeoutReservations();
  if (r2.ok()) report.reservations_expired = r2.value;
  Result<int> r3 = trades_->RemindUnreceived();
  if (r3.ok()) report.receipts_reminded = r3.value;
  Result<int> r4 = trades_->HandoverToAdmin();
  if (r4.ok()) report.trades_handed_over = r4.value;
  Result<int> r5 = moderation_->RestoreIfExpired();
  if (r5.ok()) report.users_restored = r5.value;
  audit_->LogSystem(
      "SCHEDULER_RUN", "SYSTEM", 0, OpResult::kSuccess,
      "提醒预约" + std::to_string(report.reservations_reminded) +
          " 失效预约" + std::to_string(report.reservations_expired) +
          " 提醒收货" + std::to_string(report.receipts_reminded) +
          " 移交" + std::to_string(report.trades_handed_over) +
          " 恢复" + std::to_string(report.users_restored));
  return report;
}

}  // namespace se
