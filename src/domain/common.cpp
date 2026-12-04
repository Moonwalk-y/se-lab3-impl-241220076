// Copyright 2026 Yin Yue (241220076). All rights reserved.
#include "se/domain/common.h"

#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

namespace se {
namespace {

// 北京时间偏移（展示与解析统一按 UTC+8）。
constexpr Time kBeijingOffset = 8 * kSecondsPerHour;

template <typename E>
bool ParseEnum(const std::string& s,
               const std::vector<std::pair<std::string, E>>& table,
               E* out) {
  // 大小写不敏感：表内统一大写，输入先规范化。
  std::string upper = s;
  for (char& ch : upper) {
    if (ch >= 'a' && ch <= 'z') ch = static_cast<char>(ch - 'a' + 'A');
  }
  for (const auto& kv : table) {
    if (kv.first == upper) {
      *out = kv.second;
      return true;
    }
  }
  return false;
}

// Howard Hinnant 的 civil<->days 算法（跨平台，不用系统时区API）。
std::int64_t DaysFromCivil(std::int64_t y, unsigned m, unsigned d) {
  y -= m <= 2;
  const std::int64_t era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(y - era * 400);
  const unsigned doy =
      (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + static_cast<std::int64_t>(doe) - 719468;
}

void CivilFromDays(std::int64_t z, std::int64_t* y, unsigned* m,
                   unsigned* d) {
  z += 719468;
  const std::int64_t era = (z >= 0 ? z : z - 146096) / 146097;
  const unsigned doe = static_cast<unsigned>(z - era * 146097);
  const unsigned yoe =
      (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const std::int64_t yy = static_cast<std::int64_t>(yoe) + era * 400;
  const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const unsigned mp = (5 * doy + 2) / 153;
  *d = doy - (153 * mp + 2) / 5 + 1;
  *m = mp + (mp < 10 ? 3 : -9);
  *y = yy + (*m <= 2);
}

bool IsLeap(std::int64_t y) {
  return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
}

unsigned DaysInMonth(std::int64_t y, unsigned m) {
  static const unsigned kDays[] = {31, 28, 31, 30, 31, 30,
                                   31, 31, 30, 31, 30, 31};
  if (m == 2 && IsLeap(y)) return 29;
  return kDays[m - 1];
}

bool AllDigits(const std::string& s) {
  if (s.empty()) return false;
  for (char c : s) {
    if (c < '0' || c > '9') return false;
  }
  return true;
}

}  // namespace

std::string ToString(Role v) {
  switch (v) {
    case Role::kBuyer: return "BUYER";
    case Role::kSeller: return "SELLER";
    case Role::kAdmin: return "ADMIN";
  }
  return "UNKNOWN";
}

std::string ToString(ProductStatus v) {
  switch (v) {
    case ProductStatus::kDraft: return "DRAFT";
    case ProductStatus::kPendingReview: return "PENDING_REVIEW";
    case ProductStatus::kRejected: return "REJECTED";
    case ProductStatus::kApproved: return "APPROVED";
    case ProductStatus::kOnSale: return "ON_SALE";
    case ProductStatus::kReserved: return "RESERVED";
    case ProductStatus::kOffShelf: return "OFF_SHELF";
    case ProductStatus::kBanned: return "BANNED";
    case ProductStatus::kSold: return "SOLD";
  }
  return "UNKNOWN";
}

std::string ToString(ReservationStatus v) {
  switch (v) {
    case ReservationStatus::kPending: return "PENDING";
    case ReservationStatus::kConfirmed: return "CONFIRMED";
    case ReservationStatus::kCancelled: return "CANCELLED";
    case ReservationStatus::kExpired: return "EXPIRED";
    case ReservationStatus::kInvalidated: return "INVALIDATED";
    case ReservationStatus::kCompleted: return "COMPLETED";
  }
  return "UNKNOWN";
}

std::string ToString(TradeStatus v) {
  switch (v) {
    case TradeStatus::kPendingDelivery: return "PENDING_DELIVERY";
    case TradeStatus::kPendingReceipt: return "PENDING_RECEIPT";
    case TradeStatus::kCompleted: return "COMPLETED";
    case TradeStatus::kDisputed: return "DISPUTED";
    case TradeStatus::kAdminReview: return "ADMIN_REVIEW";
    case TradeStatus::kCancelled: return "CANCELLED";
  }
  return "UNKNOWN";
}

std::string ToString(PenaltyType v) {
  switch (v) {
    case PenaltyType::kWarning: return "WARNING";
    case PenaltyType::kBan7d: return "BAN_7D";
    case PenaltyType::kBan30d: return "BAN_30D";
    case PenaltyType::kBanPermanent: return "BAN_PERMANENT";
    case PenaltyType::kPublishRestrict: return "PUBLISH_RESTRICT";
  }
  return "UNKNOWN";
}

std::string ToString(TargetType v) {
  switch (v) {
    case TargetType::kProduct: return "PRODUCT";
    case TargetType::kUser: return "USER";
    case TargetType::kTrade: return "TRADE";
  }
  return "UNKNOWN";
}

std::string ToString(CancelBy v) {
  switch (v) {
    case CancelBy::kNone: return "NONE";
    case CancelBy::kBuyer: return "BUYER";
    case CancelBy::kSeller: return "SELLER";
    case CancelBy::kSystem: return "SYSTEM";
  }
  return "UNKNOWN";
}

std::string ToString(OperatorType v) {
  switch (v) {
    case OperatorType::kUser: return "USER";
    case OperatorType::kSystem: return "SYSTEM";
  }
  return "UNKNOWN";
}

std::string ToString(OpResult v) {
  switch (v) {
    case OpResult::kSuccess: return "SUCCESS";
    case OpResult::kFailure: return "FAILURE";
  }
  return "UNKNOWN";
}

std::string ToString(ReportStatus v) {
  switch (v) {
    case ReportStatus::kPending: return "PENDING";
    case ReportStatus::kInvestigating: return "INVESTIGATING";
    case ReportStatus::kResolved: return "RESOLVED";
    case ReportStatus::kRejected: return "REJECTED";
  }
  return "UNKNOWN";
}

bool ParseRole(const std::string& s, Role* out) {
  static const std::vector<std::pair<std::string, Role>> kTable = {
      {"BUYER", Role::kBuyer},
      {"SELLER", Role::kSeller},
      {"ADMIN", Role::kAdmin}};
  return ParseEnum(s, kTable, out);
}

bool ParseProductStatus(const std::string& s, ProductStatus* out) {
  static const std::vector<std::pair<std::string, ProductStatus>>
      kTable = {
          {"DRAFT", ProductStatus::kDraft},
          {"PENDING_REVIEW", ProductStatus::kPendingReview},
          {"REJECTED", ProductStatus::kRejected},
          {"APPROVED", ProductStatus::kApproved},
          {"ON_SALE", ProductStatus::kOnSale},
          {"RESERVED", ProductStatus::kReserved},
          {"OFF_SHELF", ProductStatus::kOffShelf},
          {"BANNED", ProductStatus::kBanned},
          {"SOLD", ProductStatus::kSold}};
  return ParseEnum(s, kTable, out);
}

bool ParseReservationStatus(const std::string& s,
                            ReservationStatus* out) {
  static const std::vector<std::pair<std::string, ReservationStatus>>
      kTable = {
          {"PENDING", ReservationStatus::kPending},
          {"CONFIRMED", ReservationStatus::kConfirmed},
          {"CANCELLED", ReservationStatus::kCancelled},
          {"EXPIRED", ReservationStatus::kExpired},
          {"INVALIDATED", ReservationStatus::kInvalidated},
          {"COMPLETED", ReservationStatus::kCompleted}};
  return ParseEnum(s, kTable, out);
}

bool ParseTradeStatus(const std::string& s, TradeStatus* out) {
  static const std::vector<std::pair<std::string, TradeStatus>>
      kTable = {
          {"PENDING_DELIVERY", TradeStatus::kPendingDelivery},
          {"PENDING_RECEIPT", TradeStatus::kPendingReceipt},
          {"COMPLETED", TradeStatus::kCompleted},
          {"DISPUTED", TradeStatus::kDisputed},
          {"ADMIN_REVIEW", TradeStatus::kAdminReview},
          {"CANCELLED", TradeStatus::kCancelled}};
  return ParseEnum(s, kTable, out);
}

bool ParsePenaltyType(const std::string& s, PenaltyType* out) {
  static const std::vector<std::pair<std::string, PenaltyType>>
      kTable = {
          {"WARNING", PenaltyType::kWarning},
          {"BAN_7D", PenaltyType::kBan7d},
          {"BAN_30D", PenaltyType::kBan30d},
          {"BAN_PERMANENT", PenaltyType::kBanPermanent},
          {"PUBLISH_RESTRICT", PenaltyType::kPublishRestrict}};
  return ParseEnum(s, kTable, out);
}

bool ParseTargetType(const std::string& s, TargetType* out) {
  static const std::vector<std::pair<std::string, TargetType>>
      kTable = {{"PRODUCT", TargetType::kProduct},
                {"USER", TargetType::kUser},
                {"TRADE", TargetType::kTrade}};
  return ParseEnum(s, kTable, out);
}

bool ParseReportStatus(const std::string& s, ReportStatus* out) {
  static const std::vector<std::pair<std::string, ReportStatus>>
      kTable = {{"PENDING", ReportStatus::kPending},
                {"INVESTIGATING", ReportStatus::kInvestigating},
                {"RESOLVED", ReportStatus::kResolved},
                {"REJECTED", ReportStatus::kRejected}};
  return ParseEnum(s, kTable, out);
}

std::string ProductStatusZh(ProductStatus v) {
  switch (v) {
    case ProductStatus::kDraft: return "草稿";
    case ProductStatus::kPendingReview: return "待审核";
    case ProductStatus::kRejected: return "审核驳回";
    case ProductStatus::kApproved: return "待发布";
    case ProductStatus::kOnSale: return "在售";
    case ProductStatus::kReserved: return "已预约";
    case ProductStatus::kOffShelf: return "已下架";
    case ProductStatus::kBanned: return "违规下架";
    case ProductStatus::kSold: return "已成交";
  }
  return "未知";
}

std::string ReservationStatusZh(ReservationStatus v) {
  switch (v) {
    case ReservationStatus::kPending: return "待确认";
    case ReservationStatus::kConfirmed: return "已确认";
    case ReservationStatus::kCancelled: return "已取消";
    case ReservationStatus::kExpired: return "超时失效";
    case ReservationStatus::kInvalidated: return "被他人确认失效";
    case ReservationStatus::kCompleted: return "已完成";
  }
  return "未知";
}

std::string TradeStatusZh(TradeStatus v) {
  switch (v) {
    case TradeStatus::kPendingDelivery: return "待交付";
    case TradeStatus::kPendingReceipt: return "待收货确认";
    case TradeStatus::kCompleted: return "已完成";
    case TradeStatus::kDisputed: return "纠纷中";
    case TradeStatus::kAdminReview: return "管理员处理中";
    case TradeStatus::kCancelled: return "已取消";
  }
  return "未知";
}

std::string FormatTime(Time t) {
  if (t == 0) return "-";
  const Time local = t + kBeijingOffset;
  const std::int64_t days = local / kSecondsPerDay;
  const std::int64_t secs = local % kSecondsPerDay;
  std::int64_t y = 0;
  unsigned m = 0;
  unsigned d = 0;
  CivilFromDays(days, &y, &m, &d);
  char buf[40];
  std::snprintf(buf, sizeof(buf),
                "%04" PRId64 "-%02u-%02u %02" PRId64 ":%02" PRId64
                ":%02" PRId64,
                y, m, d, secs / 3600, secs % 3600 / 60, secs % 60);
  return std::string(buf);
}

bool ParseTime(const std::string& s, Time* out) {
  std::int64_t y = 0;
  std::int64_t mo = 0;
  std::int64_t d = 0;
  std::int64_t h = 0;
  std::int64_t mi = 0;
  std::int64_t sec = 0;
  int n = std::sscanf(s.c_str(),
                      "%" SCNd64 "-%" SCNd64 "-%" SCNd64 " %" SCNd64
                      ":%" SCNd64 ":%" SCNd64,
                      &y, &mo, &d, &h, &mi, &sec);
  if (n < 5) return false;
  if (n == 5) sec = 0;
  if (y < 1970 || y > 2100 || mo < 1 || mo > 12) return false;
  if (d < 1 || static_cast<unsigned>(d) >
                   DaysInMonth(y, static_cast<unsigned>(mo))) {
    return false;
  }
  if (h < 0 || h > 23 || mi < 0 || mi > 59 || sec < 0 || sec > 59) {
    return false;
  }
  *out = DaysFromCivil(y, static_cast<unsigned>(mo),
                       static_cast<unsigned>(d)) *
             kSecondsPerDay +
         h * 3600 + mi * 60 + sec - kBeijingOffset;
  return true;
}

std::string FormatMoney(Money cents) {
  const char* sign = cents < 0 ? "-" : "";
  const Money abs_cents = cents < 0 ? -cents : cents;
  char buf[32];
  std::snprintf(buf, sizeof(buf), "%s%" PRId64 ".%02" PRId64, sign,
                abs_cents / 100, abs_cents % 100);
  return std::string(buf);
}

bool ParseMoney(const std::string& s, Money* out) {
  if (s.empty()) return false;
  const size_t dot = s.find('.');
  const std::string int_part =
      dot == std::string::npos ? s : s.substr(0, dot);
  std::string frac =
      dot == std::string::npos ? "" : s.substr(dot + 1);
  if (int_part.empty() && frac.empty()) return false;
  if (int_part.size() > 12) return false;
  if (!int_part.empty() && !AllDigits(int_part)) return false;
  if (frac.size() > 2 || (!frac.empty() && !AllDigits(frac))) {
    return false;
  }
  while (frac.size() < 2) frac += '0';
  const Money yuan =
      int_part.empty() ? 0 : std::strtoll(int_part.c_str(), nullptr, 10);
  const Money fen = frac.empty() ? 0 : std::strtoll(frac.c_str(), nullptr, 10);
  *out = yuan * 100 + fen;
  return true;
}

std::string ToLower(const std::string& s) {
  std::string r = s;
  for (char& c : r) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  }
  return r;
}

}  // namespace se
