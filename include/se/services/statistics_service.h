// Copyright 2026 Yin Yue (241220076). All rights reserved.
// 统计服务（对应 UML StatisticsService）：管理员全局 / 卖家仅本人。
#ifndef SE_SERVICES_STATISTICS_SERVICE_H_
#define SE_SERVICES_STATISTICS_SERVICE_H_

#include "se/core/clock.h"
#include "se/core/result.h"
#include "se/domain/entities.h"
#include "se/repo/moderation_repository.h"
#include "se/repo/product_repository.h"
#include "se/repo/reservation_repository.h"
#include "se/repo/user_repository.h"

namespace se {

struct AdminStats {
  int users = 0;
  int products = 0;
  int on_sale = 0;
  int pending_review = 0;
  int trades_completed = 0;
  int disputes_open = 0;
  Money revenue = 0;  // 成交额（分，按预约价格快照）
};

struct SellerStats {
  int products = 0;
  int on_sale = 0;
  int active_reservations = 0;
  int trades_completed = 0;
  Money revenue = 0;
};

class StatisticsService {
 public:
  StatisticsService(UserRepository* users, ProductRepository* products,
                    TradeRepository* trades,
                    ReservationRepository* reservations,
                    ReportRepository* reports, Clock* clock)
      : users_(users),
        products_(products),
        trades_(trades),
        reservations_(reservations),
        reports_(reports),
        clock_(clock) {}

  // since=0 表示全部时间；仅管理员。
  Result<AdminStats> AdminOverview(Id admin_id, Time since);
  // 卖家只能看自己的数据（服务端强制，REQ-001）。
  Result<SellerStats> SellerOverview(Id actor_id);

 private:
  UserRepository* users_;
  ProductRepository* products_;
  TradeRepository* trades_;
  ReservationRepository* reservations_;
  ReportRepository* reports_;
  Clock* clock_;
};

}  // namespace se

#endif  // SE_SERVICES_STATISTICS_SERVICE_H_
