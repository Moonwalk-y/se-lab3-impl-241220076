// Copyright 2026 Yin Yue (241220076). All rights reserved.
// 监管服务（对应 UML ModerationService）：举报处理、处罚、到期恢复、分类管理。
// REQ-013：警告→7天/30天→永久封禁；所有处罚须有原因和证据。
#ifndef SE_SERVICES_MODERATION_SERVICE_H_
#define SE_SERVICES_MODERATION_SERVICE_H_

#include <string>
#include <vector>

#include "se/core/clock.h"
#include "se/core/result.h"
#include "se/domain/entities.h"
#include "se/repo/moderation_repository.h"
#include "se/repo/product_repository.h"
#include "se/repo/user_repository.h"
#include "se/services/product_service.h"
#include "se/services/support_service.h"
#include "se/services/trade_service.h"

namespace se {

class ModerationService {
 public:
  ModerationService(UserRepository* users, CategoryRepository* categories,
                    ProductRepository* products, ReportRepository* reports,
                    PenaltyRepository* penalties, TradeService* trades,
                    NotificationService* notifications,
                    AuditLogService* audit, Clock* clock)
      : users_(users),
        categories_(categories),
        products_(products),
        reports_(reports),
        penalties_(penalties),
        trades_(trades),
        notifications_(notifications),
        audit_(audit),
        clock_(clock) {}

  Result<std::vector<Report>> ListReports(Id admin_id, bool pending_only);
  Status StartInvestigation(Id admin_id, Id report_id);
  Status RejectReport(Id admin_id, Id report_id,
                      const std::string& reason);
  // 商品/用户类举报结案；交易纠纷须走 ResolveTradeDispute。
  Status ResolveReport(Id admin_id, Id report_id,
                       const std::string& result_text);
  Status ResolveTradeDispute(Id admin_id, Id report_id, bool complete,
                             const std::string& reason);
  // 处罚：原因与证据必填；不能处罚管理员。
  Status Punish(Id admin_id, Id user_id, PenaltyType type,
                const std::string& reason, const std::string& evidence_ref);
  // 定时任务：封禁/发布限制到期自动恢复（REQ-015）。
  Result<int> RestoreIfExpired();
  // 分类管理（REQ-013）。
  Result<Id> AddCategory(Id admin_id, const std::string& name,
                         Id parent_id, int sort_order);
  Status UpdateCategory(Id admin_id, Id category_id,
                        const std::string& name, bool enabled,
                        int sort_order);
  Result<std::vector<User>> ListUsers(Id admin_id);
  Result<std::vector<Penalty>> ListPenalties(Id admin_id, Id user_id);

 private:
  Result<User> LoadAdmin(Id admin_id);

  UserRepository* users_;
  CategoryRepository* categories_;
  ProductRepository* products_;
  ReportRepository* reports_;
  PenaltyRepository* penalties_;
  TradeService* trades_;
  NotificationService* notifications_;
  AuditLogService* audit_;
  Clock* clock_;
};

}  // namespace se

#endif  // SE_SERVICES_MODERATION_SERVICE_H_
