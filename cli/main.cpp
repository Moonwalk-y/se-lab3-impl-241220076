// Copyright 2026 Yin Yue (241220076). All rights reserved.
// 命令行客户端（表现层，对应组件图中的前端；本课程实现为 CLI）。
// 用法：se_cli [--db 路径] [--quiet]
// 交互输入命令，也可通过管道/重定向执行脚本（每行一条命令）。
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#ifdef _WIN32
#include <io.h>
#include <windows.h>
#else
#include <unistd.h>
#endif

#include "se/app/context.h"
#include "se/domain/common.h"
#include "se/services/auth_service.h"

namespace {

using se::AppContext;
using se::AuditLog;
using se::AuditQuery;
using se::Category;
using se::Clock;
using se::Evidence;
using se::Id;
using se::Money;
using se::Notification;
using se::Penalty;
using se::PenaltyType;
using se::Product;
using se::ProductForm;
using se::ProductStatus;
using se::Report;
using se::Reservation;
using se::Result;
using se::Role;
using se::SchedulerReport;
using se::SearchCriteria;
using se::Status;
using se::Time;
using se::Trade;
using se::User;

struct Session {
  AppContext* ctx = nullptr;
  Id user_id = 0;
  bool quit = false;
};

// ---- 基础工具 ----

std::vector<std::string> Tokenize(const std::string& line) {
  std::vector<std::string> tokens;
  std::string cur;
  bool in_quotes = false;
  bool has_token = false;
  for (char ch : line) {
    if (ch == '"') {
      in_quotes = !in_quotes;
      has_token = true;
    } else if (!in_quotes && (ch == ' ' || ch == '\t' || ch == '\r')) {
      if (has_token) {
        tokens.push_back(cur);
        cur.clear();
        has_token = false;
      }
    } else {
      cur += ch;
      has_token = true;
    }
  }
  if (has_token) tokens.push_back(cur);
  return tokens;
}

bool ParseId(const std::string& s, Id* out) {
  if (s.empty()) return false;
  char* end = nullptr;
  std::int64_t v = std::strtoll(s.c_str(), &end, 10);
  if (end == nullptr || *end != '\0' || v < 0) return false;
  *out = static_cast<Id>(v);
  return true;
}

void PrintStatus(const Status& s) {
  if (s.ok()) {
    std::cout << "[OK] " << (s.message.empty() ? "操作成功" : s.message)
              << "\n";
  } else {
    std::cout << "[错误:" << se::ErrorCodeName(s.code) << "] "
              << s.message << "\n";
  }
}

template <typename T>
bool Unwrap(const Result<T>& r, T* out) {
  if (!r.ok()) {
    PrintStatus(r.status);
    return false;
  }
  *out = r.value;
  return true;
}

bool RequireLogin(const Session& s) {
  if (s.user_id == 0) {
    std::cout << "[错误] 请先 login 登录\n";
    return false;
  }
  return true;
}

std::string RoleZh(Role r) {
  switch (r) {
    case Role::kBuyer: return "买家";
    case Role::kSeller: return "卖家";
    case Role::kAdmin: return "管理员";
  }
  return "?";
}

// ---- 展示 ----

void PrintProductLine(const Product& p) {
  std::cout << "#" << p.id << " [" << se::ProductStatusZh(p.status)
            << "] " << p.title << "  ￥" << se::FormatMoney(p.price)
            << "  分类" << p.category_id << "  卖家" << p.seller_id
            << "  v" << p.version << "  浏览" << p.view_count << "\n";
}

void PrintProductDetail(const Product& p) {
  PrintProductLine(p);
  std::cout << "  描述: " << p.description << "\n";
  std::cout << "  图片: " << se::JoinImages(p.images) << "\n";
  std::cout << "  创建: " << se::FormatTime(p.created_at)
            << "  更新: " << se::FormatTime(p.updated_at) << "\n";
}

void PrintReservationLine(const Reservation& r) {
  std::cout << "#" << r.id << " ["
            << se::ReservationStatusZh(r.status) << "] 商品"
            << r.product_id << " 买家" << r.buyer_id << " 快照价￥"
            << se::FormatMoney(r.price_at_reservation) << " 创建于 "
            << se::FormatTime(r.created_at) << "\n";
}

void PrintTradeLine(const Trade& t) {
  std::cout << "#" << t.id << " [" << se::TradeStatusZh(t.status)
            << "] 预约" << t.reservation_id << " 商品" << t.product_id
            << " 买家" << t.buyer_id << " 卖家" << t.seller_id << "\n";
}

void PrintTradeDetail(const Trade& t) {
  PrintTradeLine(t);
  std::cout << "  交付时间: " << se::FormatTime(t.delivery_time)
            << "  地点: "
            << (t.delivery_place.empty() ? "-" : t.delivery_place)
            << "\n";
  std::cout << "  卖家确认: " << se::FormatTime(t.seller_confirmed_at)
            << "  买家确认: " << se::FormatTime(t.buyer_confirmed_at)
            << "\n";
}

void PrintReportLine(const Report& r) {
  std::cout << "#" << r.id << " [" << se::ToString(r.status)
            << "] 目标" << se::ToString(r.target_type) << ":"
            << r.target_id << " 举报人" << r.reporter_id << " 原因: "
            << r.reason << "\n";
  if (!r.result.empty()) {
    std::cout << "  处理结果: " << r.result << "  处理人"
              << r.handler_id << "\n";
  }
}

// ---- 命令实现 ----

void CmdHelp() {
  std::cout <<
      "== 账号 ==\n"
      "  register <用户名> <密码> <buyer|seller>\n"
      "  login <用户名> <密码> | logout | whoami\n"
      "== 商品（卖家） ==\n"
      "  draft <标题> <价格元> <分类ID> [描述] [图片...]\n"
      "  edit-draft <商品ID> <标题> <价格元> <分类ID> [描述]\n"
      "  submit <商品ID> | withdraw <商品ID> | publish <商品ID>\n"
      "  update <商品ID> <标题> <价格元> <分类ID> [描述]\n"
      "  offshelf <商品ID> | relist <商品ID> | my-products\n"
      "== 浏览/搜索 ==\n"
      "  categories | product <商品ID>\n"
      "  search [关键词] [--cat N] [--min 元] [--max 元]\n"
      "         [--status 状态] [--limit N]\n"
      "== 预约 ==\n"
      "  reserve <商品ID> [期望版本] | cancel-reservation <预约ID> <原因>\n"
      "  my-reservations | seller-reservations | confirm <预约ID>\n"
      "== 交易 ==\n"
      "  my-trades | trade <交易ID>\n"
      "  deliver <交易ID> <地点> [\"YYYY-MM-DD HH:MM\"]\n"
      "  receipt <交易ID> | dispute <交易ID> <原因>\n"
      "  evidence <交易ID> <文件路径> [说明] | trade-evidence <交易ID>\n"
      "== 举报/通知/统计 ==\n"
      "  report <product|user> <目标ID> <原因>\n"
      "  notifications [unread] | read-notification <通知ID>\n"
      "  stats [--since \"YYYY-MM-DD HH:MM\"] | scheduler | time\n"
      "== 管理员 ==\n"
      "  review-list | review <商品ID> <pass|reject> [原因]\n"
      "  ban-product <商品ID> <原因>\n"
      "  reports [pending] | investigate <举报ID>\n"
      "  reject-report <举报ID> <原因> | resolve-report <举报ID> <说明>\n"
      "  resolve-dispute <举报ID> <complete|cancel> <原因>\n"
      "  punish <用户ID> <warning|ban7d|ban30d|permanent|restrict>\n"
      "         <原因> <证据引用>\n"
      "  users | penalties [用户ID] | all-trades\n"
      "  add-category <名称> [父分类ID] [排序]\n"
      "  update-category <分类ID> <名称> <on|off> [排序]\n"
      "  logs [--action A] [--target T] [--limit N]\n"
      "  quit\n"
      "提示：含空格的参数用英文双引号包裹；# 开头行为注释。\n";
}

void CmdRegister(Session* s, const std::vector<std::string>& a) {
  if (a.size() < 4) {
    std::cout << "用法: register <用户名> <密码> <buyer|seller>\n";
    return;
  }
  Role role = Role::kBuyer;
  std::string upper = se::ToLower(a[3]);
  if (upper == "seller") {
    role = Role::kSeller;
  } else if (upper != "buyer") {
    std::cout << "[错误] 角色只能是 buyer 或 seller\n";
    return;
  }
  Result<User> r = s->ctx->auth.Register(a[1], a[2], role);
  User u;
  if (Unwrap(r, &u)) {
    std::cout << "[OK] 注册成功 #" << u.id << " " << u.username
              << "（" << RoleZh(u.role) << "）\n";
  }
}

void CmdLogin(Session* s, const std::vector<std::string>& a) {
  if (a.size() < 3) {
    std::cout << "用法: login <用户名> <密码>\n";
    return;
  }
  Result<User> r = s->ctx->auth.Login(a[1], a[2]);
  User u;
  if (Unwrap(r, &u)) {
    s->user_id = u.id;
    std::cout << "[OK] 欢迎, " << u.username << "（" << RoleZh(u.role)
              << "）\n";
  }
}

void CmdWhoami(Session* s) {
  if (!RequireLogin(*s)) return;
  Result<User> r = s->ctx->auth.CurrentUser(s->user_id);
  User u;
  if (!Unwrap(r, &u)) {
    s->user_id = 0;
    return;
  }
  const Time now = s->ctx->clock->Now();
  std::cout << "#" << u.id << " " << u.username << "（"
            << RoleZh(u.role) << "）\n";
  std::cout << "  封禁: "
            << (u.ban_permanent ? "永久"
                : u.IsBanned(now) ? "至 " + se::FormatTime(u.ban_until)
                                  : "无")
            << "\n";
  std::cout << "  发布限制: " << (u.publish_restricted ? "是" : "否")
            << "  预约限制至: "
            << (u.reserve_blocked_until > now
                    ? se::FormatTime(u.reserve_blocked_until)
                    : "-")
            << "\n";
  Result<int> unread = s->ctx->notify.CountUnread(u.id);
  if (unread.ok()) {
    std::cout << "  未读通知: " << unread.value << "\n";
  }
}

// 解析商品表单：标题 价格 分类 [描述] [图片...]。
bool MakeForm(const std::vector<std::string>& a, size_t start,
              ProductForm* form) {
  if (a.size() < start + 3) {
    std::cout << "[错误] 需要 <标题> <价格元> <分类ID> [描述] [图片...]\n";
    return false;
  }
  form->title = a[start];
  if (!se::ParseMoney(a[start + 1], &form->price)) {
    std::cout << "[错误] 价格格式非法（元，最多两位小数）\n";
    return false;
  }
  if (!ParseId(a[start + 2], &form->category_id)) {
    std::cout << "[错误] 分类ID非法\n";
    return false;
  }
  if (a.size() > start + 3) form->description = a[start + 3];
  for (size_t i = start + 4; i < a.size(); ++i) {
    form->images.push_back(a[i]);
  }
  return true;
}

void CmdDraft(Session* s, const std::vector<std::string>& a, bool edit) {
  if (!RequireLogin(*s)) return;
  Id product_id = 0;
  size_t start = 1;
  if (edit) {
    if (a.size() < 2 || !ParseId(a[1], &product_id)) {
      std::cout << "用法: edit-draft <商品ID> <标题> <价格元> <分类ID>\n";
      return;
    }
    start = 2;
  }
  ProductForm form;
  if (!MakeForm(a, start, &form)) return;
  Result<Id> r = s->ctx->product_svc.SaveDraft(s->user_id, form,
                                               product_id);
  Id id = 0;
  if (Unwrap(r, &id)) {
    std::cout << "[OK] 草稿已保存 #" << id << "\n";
  }
}

void CmdUpdate(Session* s, const std::vector<std::string>& a) {
  if (!RequireLogin(*s)) return;
  Id product_id = 0;
  if (a.size() < 2 || !ParseId(a[1], &product_id)) {
    std::cout << "用法: update <商品ID> <标题> <价格元> <分类ID> [描述]\n";
    return;
  }
  ProductForm form;
  if (!MakeForm(a, 2, &form)) return;
  PrintStatus(s->ctx->product_svc.Update(s->user_id, product_id, form));
}

void CmdSimpleProductAction(Session* s, const std::vector<std::string>& a,
                            const std::string& action) {
  if (!RequireLogin(*s)) return;
  Id id = 0;
  if (a.size() < 2 || !ParseId(a[1], &id)) {
    std::cout << "用法: " << action << " <商品ID>\n";
    return;
  }
  Status st;
  if (action == "submit") {
    st = s->ctx->product_svc.SubmitForReview(s->user_id, id);
  } else if (action == "withdraw") {
    st = s->ctx->product_svc.WithdrawReview(s->user_id, id);
  } else if (action == "publish") {
    st = s->ctx->product_svc.Publish(s->user_id, id);
  } else {
    st = s->ctx->product_svc.OffShelf(s->user_id, id);
  }
  PrintStatus(st);
}

void CmdSearch(Session* s, const std::vector<std::string>& a) {
  if (!RequireLogin(*s)) return;
  SearchCriteria c;
  for (size_t i = 1; i < a.size(); ++i) {
    const std::string& t = a[i];
    if (t == "--cat" && i + 1 < a.size()) {
      ParseId(a[++i], &c.category_id);
    } else if (t == "--min" && i + 1 < a.size()) {
      se::ParseMoney(a[++i], &c.min_price);
    } else if (t == "--max" && i + 1 < a.size()) {
      se::ParseMoney(a[++i], &c.max_price);
    } else if (t == "--limit" && i + 1 < a.size()) {
      c.limit = std::atoi(a[++i].c_str());
    } else if (t == "--status" && i + 1 < a.size()) {
      c.has_status = se::ParseProductStatus(se::ToLower(a[++i]),
                                            &c.status);
    } else if (t.rfind("--", 0) != 0) {
      c.keyword = t;
    }
  }
  Result<std::vector<Product>> r = s->ctx->search_svc.Search(s->user_id, c);
  std::vector<Product> list;
  if (!Unwrap(r, &list)) return;
  std::cout << "共 " << list.size() << " 条结果:\n";
  for (const Product& p : list) PrintProductLine(p);
}

void CmdReserve(Session* s, const std::vector<std::string>& a) {
  if (!RequireLogin(*s)) return;
  Id product_id = 0;
  if (a.size() < 2 || !ParseId(a[1], &product_id)) {
    std::cout << "用法: reserve <商品ID> [期望版本]\n";
    return;
  }
  int version = 0;
  if (a.size() > 2) version = std::atoi(a[2].c_str());
  Result<Id> r =
      s->ctx->reservation_svc.Create(s->user_id, product_id, version);
  Id id = 0;
  if (Unwrap(r, &id)) {
    std::cout << "[OK] 预约成功 #" << id << "，等待卖家确认\n";
  }
}

void CmdCancelReservation(Session* s, const std::vector<std::string>& a) {
  if (!RequireLogin(*s)) return;
  Id id = 0;
  if (a.size() < 3 || !ParseId(a[1], &id)) {
    std::cout << "用法: cancel-reservation <预约ID> <原因>\n";
    return;
  }
  PrintStatus(s->ctx->reservation_svc.Cancel(s->user_id, id, a[2]));
}

void CmdDeliver(Session* s, const std::vector<std::string>& a) {
  if (!RequireLogin(*s)) return;
  Id id = 0;
  if (a.size() < 3 || !ParseId(a[1], &id)) {
    std::cout << "用法: deliver <交易ID> <地点> [时间]\n";
    return;
  }
  Time delivery_time = 0;
  if (a.size() > 3 && !se::ParseTime(a[3], &delivery_time)) {
    std::cout << "[错误] 时间格式应为 \"YYYY-MM-DD HH:MM\"\n";
    return;
  }
  PrintStatus(s->ctx->trade_svc.ConfirmDelivery(s->user_id, id,
                                                delivery_time, a[2]));
}

void CmdDispute(Session* s, const std::vector<std::string>& a) {
  if (!RequireLogin(*s)) return;
  Id id = 0;
  if (a.size() < 3 || !ParseId(a[1], &id)) {
    std::cout << "用法: dispute <交易ID> <原因>\n";
    return;
  }
  Result<Id> r = s->ctx->trade_svc.RaiseDispute(s->user_id, id, a[2]);
  Id rid = 0;
  if (Unwrap(r, &rid)) {
    std::cout << "[OK] 纠纷已受理，举报单 #" << rid << "\n";
  }
}

void CmdEvidence(Session* s, const std::vector<std::string>& a) {
  if (!RequireLogin(*s)) return;
  Id id = 0;
  if (a.size() < 3 || !ParseId(a[1], &id)) {
    std::cout << "用法: evidence <交易ID> <文件路径> [说明]\n";
    return;
  }
  const std::string desc = a.size() > 3 ? a[3] : "";
  PrintStatus(s->ctx->trade_svc.UploadEvidence(s->user_id, id, a[2],
                                               desc));
}

void CmdReport(Session* s, const std::vector<std::string>& a) {
  if (!RequireLogin(*s)) return;
  if (a.size() < 4) {
    std::cout << "用法: report <product|user> <目标ID> <原因>\n";
    return;
  }
  se::TargetType type = se::TargetType::kProduct;
  if (!se::ParseTargetType(se::ToLower(a[1]), &type) ||
      type == se::TargetType::kTrade) {
    std::cout << "[错误] 目标类型只能是 product 或 user"
                 "（交易纠纷请用 dispute）\n";
    return;
  }
  Id target = 0;
  if (!ParseId(a[2], &target)) {
    std::cout << "[错误] 目标ID非法\n";
    return;
  }
  Report rep;
  rep.reporter_id = s->user_id;
  rep.target_type = type;
  rep.target_id = target;
  rep.reason = a[3];
  rep.created_at = s->ctx->clock->Now();
  Result<Id> r = s->ctx->reports.Insert(rep);
  Id id = 0;
  if (Unwrap(r, &id)) {
    std::cout << "[OK] 举报已提交 #" << id << "，等待管理员处理\n";
    s->ctx->audit.LogUser(s->user_id, "REPORT", "REPORT", id,
                          se::OpResult::kSuccess, a[3]);
  }
}

void CmdNotifications(Session* s, const std::vector<std::string>& a) {
  if (!RequireLogin(*s)) return;
  const bool unread_only = a.size() > 1 && a[1] == "unread";
  Result<std::vector<Notification>> r =
      s->ctx->notify.List(s->user_id, unread_only);
  std::vector<Notification> list;
  if (!Unwrap(r, &list)) return;
  std::cout << "共 " << list.size() << " 条通知:\n";
  for (const Notification& n : list) {
    std::cout << "#" << n.id << (n.is_read ? " [已读]" : " [未读]")
              << " " << se::FormatTime(n.created_at) << " " << n.type
              << ": " << n.content << "\n";
  }
}

void CmdStats(Session* s, const std::vector<std::string>& a) {
  if (!RequireLogin(*s)) return;
  Result<User> ur = s->ctx->auth.CurrentUser(s->user_id);
  User u;
  if (!Unwrap(ur, &u)) return;
  Time since = 0;
  for (size_t i = 1; i + 1 < a.size(); ++i) {
    if (a[i] == "--since") se::ParseTime(a[i + 1], &since);
  }
  if (u.role == Role::kAdmin) {
    Result<se::AdminStats> r =
        s->ctx->stats_svc.AdminOverview(s->user_id, since);
    se::AdminStats st;
    if (!Unwrap(r, &st)) return;
    std::cout << "== 平台统计 ==\n"
              << "  用户数: " << st.users << "\n"
              << "  商品数: " << st.products
              << "（在售 " << st.on_sale
              << "，待审核 " << st.pending_review << "）\n"
              << "  已完成交易: " << st.trades_completed << "\n"
              << "  未结举报/纠纷: " << st.disputes_open << "\n"
              << "  成交额: ￥" << se::FormatMoney(st.revenue) << "\n";
  } else {
    Result<se::SellerStats> r =
        s->ctx->stats_svc.SellerOverview(s->user_id);
    se::SellerStats st;
    if (!Unwrap(r, &st)) return;
    std::cout << "== 我的统计 ==\n"
              << "  商品数: " << st.products
              << "（在售 " << st.on_sale << "）\n"
              << "  有效预约: " << st.active_reservations << "\n"
              << "  已完成交易: " << st.trades_completed << "\n"
              << "  成交额: ￥" << se::FormatMoney(st.revenue) << "\n";
  }
}

void CmdScheduler(Session* s) {
  SchedulerReport rep = s->ctx->scheduler.RunAll();
  std::cout << "[OK] 定时任务执行完毕:\n"
            << "  24h预约提醒: " << rep.reservations_reminded << "\n"
            << "  72h预约失效: " << rep.reservations_expired << "\n"
            << "  48h收货提醒: " << rep.receipts_reminded << "\n"
            << "  7天移交管理员: " << rep.trades_handed_over << "\n"
            << "  处罚到期恢复: " << rep.users_restored << "\n";
}

void CmdReview(Session* s, const std::vector<std::string>& a) {
  if (!RequireLogin(*s)) return;
  Id id = 0;
  if (a.size() < 3 || !ParseId(a[1], &id)) {
    std::cout << "用法: review <商品ID> <pass|reject> [原因]\n";
    return;
  }
  const bool pass = a[2] == "pass";
  if (!pass && a[2] != "reject") {
    std::cout << "[错误] 审核动作只能是 pass 或 reject\n";
    return;
  }
  const std::string reason = a.size() > 3 ? a[3] : "";
  PrintStatus(s->ctx->product_svc.Review(s->user_id, id, pass, reason));
}

void CmdResolveDispute(Session* s, const std::vector<std::string>& a) {
  if (!RequireLogin(*s)) return;
  Id id = 0;
  if (a.size() < 4 || !ParseId(a[1], &id)) {
    std::cout << "用法: resolve-dispute <举报ID> <complete|cancel> <原因>\n";
    return;
  }
  if (a[2] != "complete" && a[2] != "cancel") {
    std::cout << "[错误] 裁决只能是 complete 或 cancel\n";
    return;
  }
  PrintStatus(s->ctx->moderation_svc.ResolveTradeDispute(
      s->user_id, id, a[2] == "complete", a[3]));
}

void CmdPunish(Session* s, const std::vector<std::string>& a) {
  if (!RequireLogin(*s)) return;
  if (a.size() < 5) {
    std::cout << "用法: punish <用户ID> <warning|ban7d|ban30d|permanent|"
                 "restrict> <原因> <证据引用>\n";
    return;
  }
  Id user_id = 0;
  if (!ParseId(a[1], &user_id)) {
    std::cout << "[错误] 用户ID非法\n";
    return;
  }
  std::string type_str = se::ToLower(a[2]);
  if (type_str == "ban7d") type_str = "ban_7d";
  if (type_str == "ban30d") type_str = "ban_30d";
  if (type_str == "permanent") type_str = "ban_permanent";
  if (type_str == "restrict") type_str = "publish_restrict";
  PenaltyType type = PenaltyType::kWarning;
  if (!se::ParsePenaltyType(type_str, &type)) {
    std::cout << "[错误] 处罚类型非法\n";
    return;
  }
  PrintStatus(s->ctx->moderation_svc.Punish(s->user_id, user_id, type,
                                            a[3], a[4]));
}

void CmdCategory(Session* s, const std::vector<std::string>& a, bool add) {
  if (!RequireLogin(*s)) return;
  if (add) {
    if (a.size() < 2) {
      std::cout << "用法: add-category <名称> [父分类ID] [排序]\n";
      return;
    }
    Id parent = 0;
    int sort = 0;
    if (a.size() > 2) ParseId(a[2], &parent);
    if (a.size() > 3) sort = std::atoi(a[3].c_str());
    Result<Id> r =
        s->ctx->moderation_svc.AddCategory(s->user_id, a[1], parent, sort);
    Id id = 0;
    if (Unwrap(r, &id)) std::cout << "[OK] 分类已创建 #" << id << "\n";
  } else {
    Id id = 0;
    if (a.size() < 4 || !ParseId(a[1], &id)) {
      std::cout << "用法: update-category <分类ID> <名称> <on|off> [排序]\n";
      return;
    }
    int sort = a.size() > 4 ? std::atoi(a[4].c_str()) : 0;
    PrintStatus(s->ctx->moderation_svc.UpdateCategory(
        s->user_id, id, a[2], a[3] == "on", sort));
  }
}

void CmdLogs(Session* s, const std::vector<std::string>& a) {
  if (!RequireLogin(*s)) return;
  AuditQuery q;
  for (size_t i = 1; i + 1 < a.size(); ++i) {
    if (a[i] == "--action") {
      q.action = a[++i];
    } else if (a[i] == "--target") {
      q.target_type = a[++i];
    } else if (a[i] == "--limit") {
      q.limit = std::atoi(a[++i].c_str());
    } else if (a[i] == "--operator") {
      ParseId(a[++i], &q.operator_id);
    }
  }
  Result<std::vector<AuditLog>> r = s->ctx->audit.Query(s->user_id, q);
  std::vector<AuditLog> list;
  if (!Unwrap(r, &list)) return;
  std::cout << "共 " << list.size() << " 条日志:\n";
  for (const AuditLog& log : list) {
    std::cout << "#" << log.id << " " << se::FormatTime(log.created_at)
              << " " << se::ToString(log.operator_type) << ":"
              << log.operator_id << " " << log.action << " -> "
              << log.target_type << ":" << log.target_id << " ["
              << se::ToString(log.result) << "] " << log.detail << "\n";
  }
}

// ---- 分发 ----

void Dispatch(Session* s, const std::vector<std::string>& a) {
  const std::string& cmd = a[0];
  AppContext* c = s->ctx;
  if (cmd == "help") {
    CmdHelp();
  } else if (cmd == "quit" || cmd == "exit") {
    s->quit = true;
  } else if (cmd == "register") {
    CmdRegister(s, a);
  } else if (cmd == "login") {
    CmdLogin(s, a);
  } else if (cmd == "logout") {
    if (RequireLogin(*s)) {
      PrintStatus(c->auth.Logout(s->user_id));
      s->user_id = 0;
    }
  } else if (cmd == "whoami") {
    CmdWhoami(s);
  } else if (cmd == "time") {
    std::cout << "当前时间(北京): " << se::FormatTime(c->clock->Now())
              << "\n";
  } else if (cmd == "categories") {
    Result<std::vector<Category>> r = c->categories.ListAll();
    std::vector<Category> list;
    if (!Unwrap(r, &list)) return;
    for (const Category& cat : list) {
      std::cout << "#" << cat.id << " " << cat.name
                << (cat.enabled ? "" : "（停用）") << " 父"
                << cat.parent_id << " 排序" << cat.sort_order << "\n";
    }
  } else if (cmd == "draft") {
    CmdDraft(s, a, false);
  } else if (cmd == "edit-draft") {
    CmdDraft(s, a, true);
  } else if (cmd == "update") {
    CmdUpdate(s, a);
  } else if (cmd == "submit" || cmd == "withdraw" || cmd == "publish" ||
             cmd == "offshelf") {
    CmdSimpleProductAction(s, a, cmd);
  } else if (cmd == "relist") {
    if (!RequireLogin(*s)) return;
    Id id = 0;
    if (a.size() < 2 || !ParseId(a[1], &id)) {
      std::cout << "用法: relist <商品ID>\n";
      return;
    }
    ProductForm form;
    Result<Product> pr = c->product_svc.GetForView(s->user_id, id);
    Product p;
    if (!Unwrap(pr, &p)) return;
    form.title = p.title;
    form.description = p.description;
    form.category_id = p.category_id;
    form.price = p.price;
    form.images = p.images;
    PrintStatus(c->product_svc.Update(s->user_id, id, form));
  } else if (cmd == "my-products") {
    if (!RequireLogin(*s)) return;
    Result<std::vector<Product>> r = c->product_svc.ListMine(s->user_id);
    std::vector<Product> list;
    if (!Unwrap(r, &list)) return;
    for (const Product& p : list) PrintProductLine(p);
  } else if (cmd == "product") {
    if (!RequireLogin(*s)) return;
    Id id = 0;
    if (a.size() < 2 || !ParseId(a[1], &id)) {
      std::cout << "用法: product <商品ID>\n";
      return;
    }
    Result<Product> r = c->product_svc.GetForView(s->user_id, id);
    Product p;
    if (Unwrap(r, &p)) PrintProductDetail(p);
  } else if (cmd == "search") {
    CmdSearch(s, a);
  } else if (cmd == "reserve") {
    CmdReserve(s, a);
  } else if (cmd == "cancel-reservation") {
    CmdCancelReservation(s, a);
  } else if (cmd == "confirm") {
    if (!RequireLogin(*s)) return;
    Id id = 0;
    if (a.size() < 2 || !ParseId(a[1], &id)) {
      std::cout << "用法: confirm <预约ID>\n";
      return;
    }
    PrintStatus(c->reservation_svc.ConfirmBySeller(s->user_id, id));
  } else if (cmd == "my-reservations" || cmd == "seller-reservations") {
    if (!RequireLogin(*s)) return;
    Result<std::vector<Reservation>> r =
        cmd == "my-reservations"
            ? c->reservation_svc.ListMine(s->user_id)
            : c->reservation_svc.ListForSeller(s->user_id);
    std::vector<Reservation> list;
    if (!Unwrap(r, &list)) return;
    for (const Reservation& res : list) PrintReservationLine(res);
  } else if (cmd == "my-trades") {
    if (!RequireLogin(*s)) return;
    Result<std::vector<Trade>> r = c->trade_svc.ListMine(s->user_id);
    std::vector<Trade> list;
    if (!Unwrap(r, &list)) return;
    for (const Trade& t : list) PrintTradeLine(t);
  } else if (cmd == "trade") {
    if (!RequireLogin(*s)) return;
    Id id = 0;
    if (a.size() < 2 || !ParseId(a[1], &id)) {
      std::cout << "用法: trade <交易ID>\n";
      return;
    }
    Result<Trade> r = c->trade_svc.GetForParty(s->user_id, id);
    Trade t;
    if (Unwrap(r, &t)) PrintTradeDetail(t);
  } else if (cmd == "deliver") {
    CmdDeliver(s, a);
  } else if (cmd == "receipt") {
    if (!RequireLogin(*s)) return;
    Id id = 0;
    if (a.size() < 2 || !ParseId(a[1], &id)) {
      std::cout << "用法: receipt <交易ID>\n";
      return;
    }
    PrintStatus(c->trade_svc.ConfirmReceipt(s->user_id, id));
  } else if (cmd == "dispute") {
    CmdDispute(s, a);
  } else if (cmd == "evidence") {
    CmdEvidence(s, a);
  } else if (cmd == "trade-evidence") {
    if (!RequireLogin(*s)) return;
    Id id = 0;
    if (a.size() < 2 || !ParseId(a[1], &id)) {
      std::cout << "用法: trade-evidence <交易ID>\n";
      return;
    }
    Result<std::vector<Evidence>> r =
        c->trade_svc.ListEvidence(s->user_id, id);
    std::vector<Evidence> list;
    if (!Unwrap(r, &list)) return;
    for (const Evidence& e : list) {
      std::cout << "#" << e.id << " 上传者" << e.uploader_id << " "
                << e.file_url << " " << e.description << " "
                << se::FormatTime(e.uploaded_at) << "\n";
    }
  } else if (cmd == "report") {
    CmdReport(s, a);
  } else if (cmd == "notifications") {
    CmdNotifications(s, a);
  } else if (cmd == "read-notification") {
    if (!RequireLogin(*s)) return;
    Id id = 0;
    if (a.size() < 2 || !ParseId(a[1], &id)) {
      std::cout << "用法: read-notification <通知ID>\n";
      return;
    }
    PrintStatus(c->notify.MarkRead(s->user_id, id));
  } else if (cmd == "stats") {
    CmdStats(s, a);
  } else if (cmd == "scheduler") {
    CmdScheduler(s);
  } else if (cmd == "review-list") {
    if (!RequireLogin(*s)) return;
    Result<std::vector<Product>> r =
        c->product_svc.ListForReview(s->user_id);
    std::vector<Product> list;
    if (!Unwrap(r, &list)) return;
    for (const Product& p : list) PrintProductLine(p);
  } else if (cmd == "review") {
    CmdReview(s, a);
  } else if (cmd == "ban-product") {
    if (!RequireLogin(*s)) return;
    Id id = 0;
    if (a.size() < 3 || !ParseId(a[1], &id)) {
      std::cout << "用法: ban-product <商品ID> <原因>\n";
      return;
    }
    PrintStatus(c->product_svc.BanProduct(s->user_id, id, a[2]));
  } else if (cmd == "reports") {
    if (!RequireLogin(*s)) return;
    const bool pending = a.size() > 1 && a[1] == "pending";
    Result<std::vector<Report>> r =
        c->moderation_svc.ListReports(s->user_id, pending);
    std::vector<Report> list;
    if (!Unwrap(r, &list)) return;
    for (const Report& rep : list) PrintReportLine(rep);
  } else if (cmd == "investigate" || cmd == "reject-report" ||
             cmd == "resolve-report") {
    if (!RequireLogin(*s)) return;
    Id id = 0;
    if (a.size() < 2 || !ParseId(a[1], &id)) {
      std::cout << "用法: " << cmd << " <举报ID> [原因/说明]\n";
      return;
    }
    const std::string text = a.size() > 2 ? a[2] : "";
    Status st;
    if (cmd == "investigate") {
      st = c->moderation_svc.StartInvestigation(s->user_id, id);
    } else if (cmd == "reject-report") {
      st = c->moderation_svc.RejectReport(s->user_id, id, text);
    } else {
      st = c->moderation_svc.ResolveReport(s->user_id, id, text);
    }
    PrintStatus(st);
  } else if (cmd == "resolve-dispute") {
    CmdResolveDispute(s, a);
  } else if (cmd == "punish") {
    CmdPunish(s, a);
  } else if (cmd == "users") {
    if (!RequireLogin(*s)) return;
    Result<std::vector<User>> r = c->moderation_svc.ListUsers(s->user_id);
    std::vector<User> list;
    if (!Unwrap(r, &list)) return;
    const Time now = c->clock->Now();
    for (const User& u : list) {
      std::cout << "#" << u.id << " " << u.username << "（"
                << RoleZh(u.role) << "）"
                << (u.IsBanned(now) ? " [封禁中]" : "")
                << (u.publish_restricted ? " [限制发布]" : "") << "\n";
    }
  } else if (cmd == "penalties") {
    if (!RequireLogin(*s)) return;
    Id user_id = 0;
    if (a.size() > 1) ParseId(a[1], &user_id);
    Result<std::vector<Penalty>> r =
        c->moderation_svc.ListPenalties(s->user_id, user_id);
    std::vector<Penalty> list;
    if (!Unwrap(r, &list)) return;
    for (const Penalty& pen : list) {
      std::cout << "#" << pen.id << " 用户" << pen.user_id << " "
                << se::ToString(pen.type) << " " << pen.reason
                << " 证据:" << pen.evidence_ref << " "
                << se::FormatTime(pen.start_at) << " ~ "
                << (pen.end_at == 0 ? std::string("永久/即时")
                                    : se::FormatTime(pen.end_at))
                << "\n";
    }
  } else if (cmd == "all-trades") {
    if (!RequireLogin(*s)) return;
    Result<std::vector<Trade>> r = c->trade_svc.ListAll(s->user_id);
    std::vector<Trade> list;
    if (!Unwrap(r, &list)) return;
    for (const Trade& t : list) PrintTradeLine(t);
  } else if (cmd == "add-category") {
    CmdCategory(s, a, true);
  } else if (cmd == "update-category") {
    CmdCategory(s, a, false);
  } else if (cmd == "logs") {
    CmdLogs(s, a);
  } else {
    std::cout << "[错误] 未知命令: " << cmd << "（输入 help 查看）\n";
  }
}

bool IsInteractive() {
#ifdef _WIN32
  return _isatty(_fileno(stdin)) != 0;
#else
  return isatty(fileno(stdin)) != 0;
#endif
}

}  // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
  // Windows 控制台切换 UTF-8，保证中文正常显示。
  SetConsoleOutputCP(CP_UTF8);
  SetConsoleCP(CP_UTF8);
#endif
  std::string db_path = "se_lab3.db";
  bool quiet = false;
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--db" && i + 1 < argc) {
      db_path = argv[++i];
    } else if (arg == "--quiet") {
      quiet = true;
    }
  }
  se::AppContext ctx(db_path, nullptr);
  Status init = ctx.Init();
  if (!init.ok()) {
    std::cerr << "初始化失败: " << init.message << "\n";
    return 1;
  }
  const bool interactive = IsInteractive() && !quiet;
  if (!quiet) {
    std::cout << "二手交易系统（软件工程实验三 CLI 原型）\n"
              << "数据库: " << db_path
              << "  内置管理员: admin / admin123\n"
              << "输入 help 查看命令，quit 退出。\n";
  }
  Session session;
  session.ctx = &ctx;
  std::string line;
  while (!session.quit) {
    if (interactive) {
      std::cout << (session.user_id == 0 ? "se> " : "se(已登录)> ")
                << std::flush;
    }
    if (!std::getline(std::cin, line)) break;
    if (!line.empty() && line[0] == '#') continue;
    std::vector<std::string> tokens = Tokenize(line);
    if (tokens.empty()) continue;
    Dispatch(&session, tokens);
  }
  if (!quiet) std::cout << "再见。\n";
  return 0;
}
