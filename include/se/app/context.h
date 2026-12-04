// Copyright 2026 Yin Yue (241220076). All rights reserved.
// 应用装配层：组合根（Composition Root）。
// 对应组件图：表现层(CLI) -> 服务层 -> 数据访问层 -> SQLite。
// 依赖全部经构造函数注入，时钟可替换（测试用 FakeClock）。
#ifndef SE_APP_CONTEXT_H_
#define SE_APP_CONTEXT_H_

#include <memory>
#include <string>

#include "se/core/clock.h"
#include "se/core/database.h"
#include "se/repo/moderation_repository.h"
#include "se/repo/product_repository.h"
#include "se/repo/reservation_repository.h"
#include "se/repo/support_repository.h"
#include "se/repo/user_repository.h"
#include "se/services/auth_service.h"
#include "se/services/moderation_service.h"
#include "se/services/product_service.h"
#include "se/services/reservation_service.h"
#include "se/services/scheduler.h"
#include "se/services/statistics_service.h"
#include "se/services/support_service.h"
#include "se/services/trade_service.h"

namespace se {

class AppContext {
 public:
  // clock 为空时使用系统时钟；测试可注入 FakeClock。
  AppContext(const std::string& db_path, Clock* clock);
  // 建表 + 初始数据（管理员账号与默认分类，幂等）。
  Status Init();

  Database db;
  SystemClock system_clock;
  Clock* clock;

  SqliteUserRepository users;
  SqliteCategoryRepository categories;
  SqliteProductRepository products;
  SqliteReservationRepository reservations;
  SqliteTradeRepository trades;
  SqliteReportRepository reports;
  SqlitePenaltyRepository penalties;
  SqliteEvidenceRepository evidence;
  SqliteNotificationRepository notifications;
  SqliteAuditLogRepository audit_logs;

  AuditLogService audit;
  NotificationService notify;
  AuthService auth;
  ProductService product_svc;
  SearchService search_svc;
  ReservationService reservation_svc;
  TradeService trade_svc;
  ModerationService moderation_svc;
  StatisticsService stats_svc;
  Scheduler scheduler;
};

}  // namespace se

#endif  // SE_APP_CONTEXT_H_
