// Copyright 2026 Yin Yue (241220076). All rights reserved.
// 领域公共类型：枚举、时间与金额别名、字符串互转工具。
// 对应 UML 领域模型类图中的“核心状态枚举”包。
#ifndef SE_DOMAIN_COMMON_H_
#define SE_DOMAIN_COMMON_H_

#include <cstdint>
#include <string>

namespace se {

// 数据库主键统一类型（UML 中的 Long）。
using Id = std::int64_t;
// Unix 秒级时间戳；0 表示“未设置/空”（UML 中可空的 DateTime）。
using Time = std::int64_t;
// 金额：以“分”为单位的整数，避免浮点误差（UML 中的 Decimal）。
using Money = std::int64_t;

constexpr Time kSecondsPerHour = 3600;
constexpr Time kSecondsPerDay = 86400;

// 用户角色（REQ-001）。
enum class Role { kBuyer, kSeller, kAdmin };

// 商品生命周期状态（REQ-003/004/005，状态图一）。
enum class ProductStatus {
  kDraft,          // 草稿
  kPendingReview,  // 待审核
  kRejected,       // 审核驳回
  kApproved,       // 待发布
  kOnSale,         // 在售
  kReserved,       // 已预约
  kOffShelf,       // 已下架
  kBanned,         // 违规下架（终态）
  kSold,           // 已成交（终态）
};

// 预约生命周期状态（REQ-007/008/009/010，状态图二）。
enum class ReservationStatus {
  kPending,      // 待确认
  kConfirmed,    // 已确认
  kCancelled,    // 已取消
  kExpired,      // 超时失效
  kInvalidated,  // 被他人确认失效
  kCompleted,    // 已完成
};

// 交易状态。kCancelled 为实现期新增：已确认预约被取消时，
// 对应交易必须有一个终态，否则悬空（设计修订点，见 ai-log）。
enum class TradeStatus {
  kPendingDelivery,  // 待交付
  kPendingReceipt,   // 待收货确认
  kCompleted,        // 已完成
  kDisputed,         // 纠纷中
  kAdminReview,      // 管理员处理中
  kCancelled,        // 已取消（随预约取消）
};

// 处罚类型（REQ-013）。
enum class PenaltyType {
  kWarning,          // 警告
  kBan7d,            // 封禁7天
  kBan30d,           // 封禁30天
  kBanPermanent,     // 永久封禁
  kPublishRestrict,  // 限制发布
};

// 举报/纠纷目标类型（纠纷复用 Report，targetType=kTrade）。
enum class TargetType { kProduct, kUser, kTrade };

// 预约取消发起方。
enum class CancelBy { kNone, kBuyer, kSeller, kSystem };

// 审计日志操作者类型（系统自动操作 operatorId=0）。
enum class OperatorType { kUser, kSystem };

// 操作结果（失败操作也要留痕，REQ-015）。
enum class OpResult { kSuccess, kFailure };

// 举报处理状态。
enum class ReportStatus {
  kPending,       // 待处理
  kInvestigating,  // 调查中
  kResolved,      // 已处理
  kRejected,      // 驳回
};

// ---- 枚举 <-> 字符串（持久化与 CLI 展示用，存字符串保证库可读） ----
std::string ToString(Role v);
std::string ToString(ProductStatus v);
std::string ToString(ReservationStatus v);
std::string ToString(TradeStatus v);
std::string ToString(PenaltyType v);
std::string ToString(TargetType v);
std::string ToString(CancelBy v);
std::string ToString(OperatorType v);
std::string ToString(OpResult v);
std::string ToString(ReportStatus v);

bool ParseRole(const std::string& s, Role* out);
bool ParseProductStatus(const std::string& s, ProductStatus* out);
bool ParseReservationStatus(const std::string& s, ReservationStatus* out);
bool ParseTradeStatus(const std::string& s, TradeStatus* out);
bool ParsePenaltyType(const std::string& s, PenaltyType* out);
bool ParseTargetType(const std::string& s, TargetType* out);
bool ParseReportStatus(const std::string& s, ReportStatus* out);

// 商品状态的中文名（CLI 提示用）。
std::string ProductStatusZh(ProductStatus v);
std::string ReservationStatusZh(ReservationStatus v);
std::string TradeStatusZh(TradeStatus v);

// ---- 时间工具（统一按北京时间 UTC+8 展示/解析，跨平台自实现） ----
// "2026-12-04 11:30:00"；t==0 返回 "-"。
std::string FormatTime(Time t);
// 解析 "YYYY-MM-DD HH:MM[:SS]"（北京时间），失败返回 false。
bool ParseTime(const std::string& s, Time* out);

// ---- 金额工具 ----
// 1250 -> "12.50"。
std::string FormatMoney(Money cents);
// 解析 "12.50"/"12"（元），最多两位小数，负数/非法返回 false。
bool ParseMoney(const std::string& s, Money* out);

// 字符串小写化（搜索关键词不区分大小写）。
std::string ToLower(const std::string& s);

}  // namespace se

#endif  // SE_DOMAIN_COMMON_H_
