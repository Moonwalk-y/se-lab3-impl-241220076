// Copyright 2026 Yin Yue (241220076). All rights reserved.
#include "se/services/statistics_service.h"

#include "se/services/auth_service.h"

namespace se {

Result<AdminStats> StatisticsService::AdminOverview(Id admin_id,
                                                    Time since) {
  Result<User> admin = users_->FindById(admin_id);
  if (!admin.ok()) {
    return Result<AdminStats>::Fail(admin.status.code,
                                    admin.status.message);
  }
  Status perm = RequireAdminRole(admin.value);
  if (!perm.ok()) {
    return Result<AdminStats>::Fail(perm.code, perm.message);
  }
  AdminStats stats;
  Result<int> users = users_->Count();
  if (!users.ok()) {
    return Result<AdminStats>::Fail(users.status.code,
                                    users.status.message);
  }
  stats.users = users.value;
  Result<std::vector<Product>> products = products_->ListAll();
  if (!products.ok()) {
    return Result<AdminStats>::Fail(products.status.code,
                                    products.status.message);
  }
  stats.products = static_cast<int>(products.value.size());
  for (const Product& p : products.value) {
    if (p.status == ProductStatus::kOnSale) stats.on_sale += 1;
    if (p.status == ProductStatus::kPendingReview) {
      stats.pending_review += 1;
    }
  }
  Result<int> completed = trades_->CountByStatus(TradeStatus::kCompleted);
  if (completed.ok()) stats.trades_completed = completed.value;
  Result<std::vector<Report>> pending =
      reports_->ListByStatus(ReportStatus::kPending);
  Result<std::vector<Report>> investigating =
      reports_->ListByStatus(ReportStatus::kInvestigating);
  if (pending.ok()) {
    stats.disputes_open += static_cast<int>(pending.value.size());
  }
  if (investigating.ok()) {
    stats.disputes_open += static_cast<int>(investigating.value.size());
  }
  Result<Money> revenue = trades_->SumCompletedRevenue(0, since);
  if (revenue.ok()) stats.revenue = revenue.value;
  return Result<AdminStats>::Ok(stats);
}

Result<SellerStats> StatisticsService::SellerOverview(Id actor_id) {
  Result<User> actor = users_->FindById(actor_id);
  if (!actor.ok()) {
    return Result<SellerStats>::Fail(actor.status.code,
                                     actor.status.message);
  }
  SellerStats stats;
  Result<std::vector<Product>> mine = products_->ListBySeller(actor_id);
  if (!mine.ok()) {
    return Result<SellerStats>::Fail(mine.status.code,
                                     mine.status.message);
  }
  stats.products = static_cast<int>(mine.value.size());
  for (const Product& p : mine.value) {
    if (p.status == ProductStatus::kOnSale) stats.on_sale += 1;
  }
  Result<std::vector<Reservation>> resvs =
      reservations_->ListBySeller(actor_id);
  if (resvs.ok()) {
    for (const Reservation& r : resvs.value) {
      if (r.IsActive()) stats.active_reservations += 1;
    }
  }
  Result<std::vector<Trade>> trades = trades_->ListByUser(actor_id);
  if (trades.ok()) {
    for (const Trade& t : trades.value) {
      if (t.seller_id == actor_id &&
          t.status == TradeStatus::kCompleted) {
        stats.trades_completed += 1;
      }
    }
  }
  Result<Money> revenue = trades_->SumCompletedRevenue(actor_id, 0);
  if (revenue.ok()) stats.revenue = revenue.value;
  return Result<SellerStats>::Ok(stats);
}

}  // namespace se
