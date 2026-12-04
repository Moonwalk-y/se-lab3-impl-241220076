// Copyright 2026 Yin Yue (241220076). All rights reserved.
// 单元与集成测试（自研轻量断言框架，无外部依赖）。
// 覆盖：密码哈希标准向量、时间/金额工具、双状态机、事务回滚、
// 认证锁定、商品全生命周期、搜索可见性、预约并发/取消限制/超时、
// 交易交付收货/48h提醒/7天移交、纠纷裁决、处罚与到期恢复、
// 分类管理、举报处理、统计与审计权限。
#include <functional>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

#include "se/app/context.h"
#include "se/core/sha256.h"
#include "se/domain/state_machine.h"

namespace {

int g_checks = 0;
int g_failures = 0;
const char* g_current_test = "";

void CheckFailed(const char* file, int line, const char* expr) {
  ++g_failures;
  std::cout << "[FAIL] " << g_current_test << " @ " << file << ":"
            << line << "  " << expr << "\n";
}

#define CHECK(cond)                                          \
  do {                                                       \
    ++g_checks;                                              \
    if (!(cond)) CheckFailed(__FILE__, __LINE__, #cond);     \
  } while (0)

// Status 与 Result<T> 统一取错误码。
se::ErrorCode ErrCode(const se::Status& s) { return s.code; }
template <typename T>
se::ErrorCode ErrCode(const se::Result<T>& r) {
  return r.status.code;
}

#define CHECK_OK(expr) CHECK((expr).ok())
#define CHECK_ERR(expr, expected) CHECK(ErrCode(expr) == (expected))

using se::AppContext;
using se::AuditQuery;
using se::Category;
using se::ErrorCode;
using se::FakeClock;
using se::Id;
using se::Money;
using se::PenaltyType;
using se::Product;
using se::ProductForm;
using se::ProductStatus;
using se::Report;
using se::ReportStatus;
using se::Reservation;
using se::ReservationStatus;
using se::Result;
using se::Role;
using se::SearchCriteria;
using se::Status;
using se::Time;
using se::Trade;
using se::TradeStatus;
using se::User;

constexpr Time kStart = 1750000000;  // 固定起点，保证可复现
constexpr Time kHour = se::kSecondsPerHour;
constexpr Time kDay = se::kSecondsPerDay;

ProductForm MakeForm(const std::string& title, Money price) {
  ProductForm form;
  form.title = title;
  form.description = "九成新，功能正常";
  form.category_id = 1;
  form.price = price;
  form.images.push_back("img/" + title + ".jpg");
  return form;
}

// 每个测试独立的内存库 + 可注入时钟 + 预置账号。
struct Fixture {
  FakeClock clock;
  AppContext ctx;
  Id admin = 0;
  Id seller = 0;
  Id buyer = 0;
  Id buyer2 = 0;

  Fixture() : clock(kStart), ctx(":memory:", &clock) {
    CHECK_OK(ctx.Init());
    Result<User> a = ctx.auth.Login("admin", "admin123");
    CHECK_OK(a);
    admin = a.value.id;
    Result<User> s =
        ctx.auth.Register("seller1", "pass123", Role::kSeller);
    CHECK_OK(s);
    seller = s.value.id;
    Result<User> b = ctx.auth.Register("buyer1", "pass123", Role::kBuyer);
    CHECK_OK(b);
    buyer = b.value.id;
    Result<User> b2 =
        ctx.auth.Register("buyer2", "pass123", Role::kBuyer);
    CHECK_OK(b2);
    buyer2 = b2.value.id;
  }

  // 走完整流程上架一件商品，返回商品ID。
  Id NewOnSale(const std::string& title, Money price) {
    Result<Id> d = ctx.product_svc.SaveDraft(seller, MakeForm(title, price));
    CHECK_OK(d);
    CHECK_OK(ctx.product_svc.SubmitForReview(seller, d.value));
    CHECK_OK(ctx.product_svc.Review(admin, d.value, true, ""));
    CHECK_OK(ctx.product_svc.Publish(seller, d.value));
    return d.value;
  }

  Id NewReservation(Id buyer_id, Id product_id) {
    Result<Id> r = ctx.reservation_svc.Create(buyer_id, product_id, 0);
    CHECK_OK(r);
    return r.value;
  }
};

// ---- 单元测试 ----

void TestSha256Vectors() {
  CHECK(se::Sha256Hex("") ==
        "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
  CHECK(se::Sha256Hex("abc") ==
        "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  CHECK(se::Sha256Raw("abc").size() == 32);
}

void TestPasswordHash() {
  const std::string salt = se::RandomSalt();
  CHECK(salt.size() == 32);
  const std::string h1 = se::HashPassword(salt, "secret123");
  const std::string h2 = se::HashPassword(salt, "secret123");
  const std::string h3 = se::HashPassword(se::RandomSalt(), "secret123");
  CHECK(h1 == h2);          // 同盐同密码可复现
  CHECK(h1 != h3);          // 不同盐结果不同
  CHECK(h1 != se::HashPassword(salt, "secret124"));
}

void TestTimeTools() {
  Time t = 0;
  CHECK(se::ParseTime("1970-01-01 08:00:00", &t));
  CHECK(t == 0);  // 北京时间 UTC+8
  CHECK(se::ParseTime("2024-02-29 12:00", &t));  // 闰年
  CHECK(se::FormatTime(t) == "2024-02-29 12:00:00");
  CHECK(!se::ParseTime("2023-02-29 12:00", &t));  // 平年无29日
  CHECK(!se::ParseTime("2026-13-01 00:00", &t));
  CHECK(se::ParseTime("2026-12-31 23:59:59", &t));
  CHECK(se::FormatTime(t) == "2026-12-31 23:59:59");
  CHECK(se::FormatTime(0) == "-");
}

void TestMoneyTools() {
  Money m = 0;
  CHECK(se::ParseMoney("12.50", &m) && m == 1250);
  CHECK(se::ParseMoney("12", &m) && m == 1200);
  CHECK(se::ParseMoney("0.01", &m) && m == 1);
  CHECK(!se::ParseMoney("-1", &m));
  CHECK(!se::ParseMoney("1.234", &m));
  CHECK(!se::ParseMoney("abc", &m));
  CHECK(se::FormatMoney(1250) == "12.50");
  CHECK(se::FormatMoney(0) == "0.00");
}

void TestEnumParse() {
  ProductStatus ps = ProductStatus::kDraft;
  CHECK(se::ParseProductStatus("on_sale", &ps));
  CHECK(ps == ProductStatus::kOnSale);
  CHECK(se::ParseProductStatus("ON_SALE", &ps));
  CHECK(!se::ParseProductStatus("nope", &ps));
  Role role = Role::kBuyer;
  CHECK(se::ParseRole("seller", &role) && role == Role::kSeller);
}

void TestProductStateMachine() {
  se::ProductStateMachine sm;
  ProductStatus out = ProductStatus::kDraft;
  CHECK_OK(sm.Transition(ProductStatus::kDraft, se::ProductEvent::kSubmit,
                         &out));
  CHECK(out == ProductStatus::kPendingReview);
  CHECK_OK(sm.Transition(ProductStatus::kPendingReview,
                         se::ProductEvent::kApprove, &out));
  CHECK(out == ProductStatus::kApproved);
  CHECK_OK(sm.Transition(ProductStatus::kApproved,
                         se::ProductEvent::kPublish, &out));
  CHECK(out == ProductStatus::kOnSale);
  CHECK_OK(sm.Transition(ProductStatus::kOnSale,
                         se::ProductEvent::kConfirm, &out));
  CHECK(out == ProductStatus::kReserved);
  CHECK_OK(sm.Transition(ProductStatus::kReserved,
                         se::ProductEvent::kComplete, &out));
  CHECK(out == ProductStatus::kSold);
  // 非法迁移必须拒绝。
  CHECK(!sm.Transition(ProductStatus::kDraft,
                       se::ProductEvent::kPublish, &out).ok());
  CHECK(!sm.Transition(ProductStatus::kSold,
                       se::ProductEvent::kOffShelf, &out).ok());
  CHECK(!sm.Transition(ProductStatus::kBanned,
                       se::ProductEvent::kRelist, &out).ok());
}

void TestReservationStateMachine() {
  se::ReservationStateMachine sm;
  ReservationStatus out = ReservationStatus::kPending;
  CHECK_OK(sm.Transition(ReservationStatus::kPending,
                         se::ReservationEvent::kConfirm, &out));
  CHECK(out == ReservationStatus::kConfirmed);
  CHECK_OK(sm.Transition(ReservationStatus::kConfirmed,
                         se::ReservationEvent::kComplete, &out));
  CHECK(out == ReservationStatus::kCompleted);
  CHECK_OK(sm.Transition(ReservationStatus::kPending,
                         se::ReservationEvent::kExpire, &out));
  CHECK(out == ReservationStatus::kExpired);
  CHECK(!sm.Transition(ReservationStatus::kCompleted,
                       se::ReservationEvent::kCancel, &out).ok());
  CHECK(!sm.Transition(ReservationStatus::kExpired,
                       se::ReservationEvent::kConfirm, &out).ok());
}

void TestImagesJoinSplit() {
  std::vector<std::string> imgs = {"a.jpg", "b.jpg", "c.jpg"};
  const std::string joined = se::JoinImages(imgs);
  CHECK(se::SplitImages(joined) == imgs);
  CHECK(se::SplitImages("").empty());
}

void TestTransactionRollback() {
  se::Database db(":memory:");
  CHECK(db.is_open());
  CHECK_OK(se::InitSchema(&db));
  CHECK_OK(db.Exec("INSERT INTO category(name) VALUES ('c1')"));
  {
    se::Transaction tx(&db);
    CHECK(tx.active());
    CHECK_OK(db.Exec("INSERT INTO category(name) VALUES ('c2')"));
    // 未 Commit 离开作用域 → 自动回滚。
  }
  se::Database::Stmt stmt;
  CHECK_OK(db.Prepare("SELECT COUNT(*) FROM category", &stmt));
  CHECK(stmt.Step() == se::Database::Stmt::StepResult::kRow);
  CHECK(stmt.ColumnInt(0) == 1);
}

// ---- 集成测试 ----

void TestRegisterValidation() {
  Fixture f;
  CHECK_ERR(f.ctx.auth.Register("ab", "pass123", Role::kBuyer),
            ErrorCode::kInvalidInput);
  CHECK_ERR(f.ctx.auth.Register("okname", "123", Role::kBuyer),
            ErrorCode::kInvalidInput);
  CHECK_ERR(f.ctx.auth.Register("buyer1", "pass123", Role::kBuyer),
            ErrorCode::kDuplicate);
  CHECK_ERR(f.ctx.auth.Register("bad name!", "pass123", Role::kBuyer),
            ErrorCode::kInvalidInput);
}

void TestLoginLockout() {
  Fixture f;
  // 前4次失败：普通错误；第5次失败当即触发锁定（REQ-002）。
  for (int i = 0; i < 4; ++i) {
    CHECK_ERR(f.ctx.auth.Login("buyer1", "wrong-pass"),
              ErrorCode::kInvalidInput);
  }
  CHECK_ERR(f.ctx.auth.Login("buyer1", "wrong-pass"), ErrorCode::kLocked);
  // 锁定期内即使密码正确也拒绝（锁定15分钟）。
  CHECK_ERR(f.ctx.auth.Login("buyer1", "pass123"), ErrorCode::kLocked);
  f.clock.Advance(15 * 60);
  Result<User> ok = f.ctx.auth.Login("buyer1", "pass123");
  CHECK_OK(ok);
  CHECK(ok.value.login_fail_count == 0);
}

void TestPermissionGuards() {
  Fixture f;
  const Id p = f.NewOnSale("键盘", 10000);
  // 非管理员不能审核。
  CHECK_ERR(f.ctx.product_svc.Review(f.buyer, p, true, ""),
            ErrorCode::kPermissionDenied);
  // 非管理员不能查审计。
  AuditQuery q;
  CHECK_ERR(f.ctx.audit.Query(f.buyer, q), ErrorCode::kPermissionDenied);
  // 非管理员不能看全局统计。
  CHECK_ERR(f.ctx.stats_svc.AdminOverview(f.buyer, 0),
            ErrorCode::kPermissionDenied);
  // 不能操作他人商品。
  CHECK_ERR(f.ctx.product_svc.OffShelf(f.buyer, p),
            ErrorCode::kPermissionDenied);
}

void TestProductLifecycle() {
  Fixture f;
  Result<Id> d = f.ctx.product_svc.SaveDraft(f.seller,
                                             MakeForm("教材", 3000));
  CHECK_OK(d);
  const Id p = d.value;
  // 草稿买家不可见。
  CHECK_ERR(f.ctx.product_svc.GetForView(f.buyer, p),
            ErrorCode::kNotFound);
  CHECK_OK(f.ctx.product_svc.SubmitForReview(f.seller, p));
  // 驳回必须附原因。
  CHECK_ERR(f.ctx.product_svc.Review(f.admin, p, false, ""),
            ErrorCode::kInvalidInput);
  CHECK_OK(f.ctx.product_svc.Review(f.admin, p, false, "图片不清晰"));
  Result<Product> pr = f.ctx.products.FindById(p);
  CHECK_OK(pr);
  CHECK(pr.value.status == ProductStatus::kRejected);
  // 驳回后可编辑再提交。
  CHECK_OK(f.ctx.product_svc.SaveDraft(f.seller, MakeForm("教材", 3000),
                                       p));
  CHECK_OK(f.ctx.product_svc.SubmitForReview(f.seller, p));
  CHECK_OK(f.ctx.product_svc.Review(f.admin, p, true, ""));
  // 通过后不自动上架（REQ-004）。
  pr = f.ctx.products.FindById(p);
  CHECK(pr.value.status == ProductStatus::kApproved);
  CHECK_OK(f.ctx.product_svc.Publish(f.seller, p));
  // 上架后买家可见。
  Result<Product> view = f.ctx.product_svc.GetForView(f.buyer, p);
  CHECK_OK(view);
  CHECK(view.value.status == ProductStatus::kOnSale);
}

void TestProductValidation() {
  Fixture f;
  ProductForm form = MakeForm("", 1000);
  CHECK_ERR(f.ctx.product_svc.SaveDraft(f.seller, form),
            ErrorCode::kInvalidInput);
  form = MakeForm("正常标题", 0);
  CHECK_ERR(f.ctx.product_svc.SaveDraft(f.seller, form),
            ErrorCode::kInvalidInput);
  form = MakeForm("正常标题", -5);
  CHECK_ERR(f.ctx.product_svc.SaveDraft(f.seller, form),
            ErrorCode::kInvalidInput);
  form = MakeForm("正常标题", 1000);
  form.category_id = 999;
  CHECK_ERR(f.ctx.product_svc.SaveDraft(f.seller, form),
            ErrorCode::kInvalidInput);
}

void TestSearchFilters() {
  Fixture f;
  f.NewOnSale("高等数学教材", 3000);
  f.NewOnSale("机械键盘", 15000);
  f.NewOnSale("线性代数教材", 2500);
  SearchCriteria c;
  c.keyword = "教材";
  Result<std::vector<Product>> r = f.ctx.search_svc.Search(f.buyer, c);
  CHECK_OK(r);
  CHECK(r.value.size() == 2);
  c.keyword = "";
  c.min_price = 2600;
  c.max_price = 20000;
  r = f.ctx.search_svc.Search(f.buyer, c);
  CHECK_OK(r);
  CHECK(r.value.size() == 2);
  // 价格下限>上限必须提示（REQ-006）。
  c.min_price = 30000;
  c.max_price = 100;
  CHECK_ERR(f.ctx.search_svc.Search(f.buyer, c),
            ErrorCode::kInvalidInput);
}

void TestEditKeyInfoReReview() {
  Fixture f;
  const Id p = f.NewOnSale("显示器", 80000);
  const Id resv = f.NewReservation(f.buyer, p);
  ProductForm form = MakeForm("显示器", 75000);  // 改价 → 重新审核
  CHECK_OK(f.ctx.product_svc.Update(f.seller, p, form));
  Result<Product> pr = f.ctx.products.FindById(p);
  CHECK(pr.value.status == ProductStatus::kPendingReview);
  Result<Reservation> rr = f.ctx.reservations.FindById(resv);
  CHECK(rr.value.status == ReservationStatus::kCancelled);
}

void TestOffShelfCascade() {
  Fixture f;
  const Id p = f.NewOnSale("音箱", 20000);
  const Id resv = f.NewReservation(f.buyer, p);
  CHECK_OK(f.ctx.reservation_svc.ConfirmBySeller(f.seller, resv));
  Result<Trade> tr = f.ctx.trades.FindByReservationId(resv);
  CHECK_OK(tr);
  CHECK_OK(f.ctx.product_svc.OffShelf(f.seller, p));
  Result<Reservation> rr = f.ctx.reservations.FindById(resv);
  CHECK(rr.value.status == ReservationStatus::kCancelled);
  tr = f.ctx.trades.FindByReservationId(resv);
  CHECK(tr.value.status == TradeStatus::kCancelled);
  // 下架后可重新上架。
  CHECK_OK(f.ctx.product_svc.Update(
      f.seller, p, MakeForm("音箱", 20000)));
}

void TestReserveSnapshotDuplicate() {
  Fixture f;
  const Id p = f.NewOnSale("自行车", 50000);
  const Id resv = f.NewReservation(f.buyer, p);
  Result<Reservation> rr = f.ctx.reservations.FindById(resv);
  CHECK(rr.value.price_at_reservation == 50000);  // 价格快照
  // 同买家同商品重复有效预约拒绝（REQ-014）。
  CHECK_ERR(f.ctx.reservation_svc.Create(f.buyer, p, 0),
            ErrorCode::kDuplicate);
  // 其他买家可以预约（同商品多 PENDING）。
  const Id resv2 = f.NewReservation(f.buyer2, p);
  CHECK(resv2 != resv);
  // 卖家不能预约自己的商品；管理员不参与预约。
  CHECK_ERR(f.ctx.reservation_svc.Create(f.seller, p, 0),
            ErrorCode::kInvalidInput);
  CHECK_ERR(f.ctx.reservation_svc.Create(f.admin, p, 0),
            ErrorCode::kPermissionDenied);
}

void TestReserveVersionStale() {
  Fixture f;
  const Id p = f.NewOnSale("平板", 200000);
  CHECK_ERR(f.ctx.reservation_svc.Create(f.buyer, p, 99),
            ErrorCode::kVersionStale);
  Result<Product> pr = f.ctx.products.FindById(p);
  CHECK_OK(f.ctx.reservation_svc.Create(f.buyer, p, pr.value.version));
}

void TestConfirmExclusive() {
  Fixture f;
  const Id p = f.NewOnSale("显卡", 300000);
  const Id r1 = f.NewReservation(f.buyer, p);
  const Id r2 = f.NewReservation(f.buyer2, p);
  CHECK_OK(f.ctx.reservation_svc.ConfirmBySeller(f.seller, r1));
  // 其余预约立即失效（REQ-009）。
  Result<Reservation> rr2 = f.ctx.reservations.FindById(r2);
  CHECK(rr2.value.status == ReservationStatus::kInvalidated);
  Result<Product> pr = f.ctx.products.FindById(p);
  CHECK(pr.value.status == ProductStatus::kReserved);
  Result<Trade> tr = f.ctx.trades.FindByReservationId(r1);
  CHECK_OK(tr);
  CHECK(tr.value.status == TradeStatus::kPendingDelivery);
  // 重复确认被拒绝（幂等/并发守卫）。
  CHECK(!f.ctx.reservation_svc.ConfirmBySeller(f.seller, r1).ok());
  CHECK(!f.ctx.reservation_svc.ConfirmBySeller(f.seller, r2).ok());
  // 买家收到确认通知。
  Result<int> unread = f.ctx.notify.CountUnread(f.buyer);
  CHECK_OK(unread);
  CHECK(unread.value > 0);
}

void TestCancelLimit() {
  Fixture f;
  // 滚动24h内主动取消3次 → 暂停预约24h（REQ-008）。
  for (int i = 0; i < 3; ++i) {
    const Id p = f.NewOnSale("商品" + std::to_string(i), 1000);
    const Id r = f.NewReservation(f.buyer, p);
    CHECK_OK(f.ctx.reservation_svc.Cancel(f.buyer, r, "不想要了"));
  }
  const Id p4 = f.NewOnSale("商品3", 1000);
  CHECK_ERR(f.ctx.reservation_svc.Create(f.buyer, p4, 0),
            ErrorCode::kBlocked);
  // 其他买家不受影响。
  CHECK_OK(f.ctx.reservation_svc.Create(f.buyer2, p4, 0));
  // 24h 后限制解除。
  f.clock.Advance(24 * kHour + 1);
  CHECK_OK(f.ctx.reservation_svc.Create(f.buyer, p4, 0));
}

void TestReservationTimeout() {
  Fixture f;
  const Id p = f.NewOnSale("耳机", 8000);
  const Id r = f.NewReservation(f.buyer, p);
  // 24h 提醒卖家（去重）。
  f.clock.Advance(24 * kHour + 1);
  Result<int> reminded = f.ctx.reservation_svc.RemindUnconfirmed();
  CHECK_OK(reminded);
  CHECK(reminded.value == 1);
  reminded = f.ctx.reservation_svc.RemindUnconfirmed();
  CHECK(reminded.value == 0);  // 幂等
  // 72h 自动失效，商品回到在售。
  f.clock.Advance(48 * kHour);
  Result<int> expired = f.ctx.reservation_svc.ExpireTimeoutReservations();
  CHECK_OK(expired);
  CHECK(expired.value == 1);
  Result<Reservation> rr = f.ctx.reservations.FindById(r);
  CHECK(rr.value.status == ReservationStatus::kExpired);
  Result<Product> pr = f.ctx.products.FindById(p);
  CHECK(pr.value.status == ProductStatus::kOnSale);
  expired = f.ctx.reservation_svc.ExpireTimeoutReservations();
  CHECK(expired.value == 0);  // 幂等
}

void TestTradeHappyPath() {
  Fixture f;
  const Id p = f.NewOnSale("路由器", 12000);
  const Id r = f.NewReservation(f.buyer, p);
  CHECK_OK(f.ctx.reservation_svc.ConfirmBySeller(f.seller, r));
  Result<Trade> tr = f.ctx.trades.FindByReservationId(r);
  const Id t = tr.value.id;
  // 非卖家不能确认交付。
  CHECK_ERR(f.ctx.trade_svc.ConfirmDelivery(f.buyer, t, 0, "东门"),
            ErrorCode::kPermissionDenied);
  CHECK_OK(f.ctx.trade_svc.ConfirmDelivery(f.seller, t, 0, "东门"));
  tr = f.ctx.trades.FindById(t);
  CHECK(tr.value.status == TradeStatus::kPendingReceipt);
  // 非买家不能确认收货。
  CHECK_ERR(f.ctx.trade_svc.ConfirmReceipt(f.seller, t),
            ErrorCode::kPermissionDenied);
  CHECK_OK(f.ctx.trade_svc.ConfirmReceipt(f.buyer, t));
  tr = f.ctx.trades.FindById(t);
  CHECK(tr.value.status == TradeStatus::kCompleted);
  Result<Reservation> rr = f.ctx.reservations.FindById(r);
  CHECK(rr.value.status == ReservationStatus::kCompleted);
  Result<Product> pr = f.ctx.products.FindById(p);
  CHECK(pr.value.status == ProductStatus::kSold);
  // 重复确认收货被拒绝。
  CHECK(!f.ctx.trade_svc.ConfirmReceipt(f.buyer, t).ok());
  // 卖家统计：成交额=快照价。
  Result<se::SellerStats> stats = f.ctx.stats_svc.SellerOverview(f.seller);
  CHECK_OK(stats);
  CHECK(stats.value.trades_completed == 1);
  CHECK(stats.value.revenue == 12000);
}

void TestReceiptReminderAndHandover() {
  Fixture f;
  const Id p = f.NewOnSale("台灯", 5000);
  const Id r = f.NewReservation(f.buyer, p);
  CHECK_OK(f.ctx.reservation_svc.ConfirmBySeller(f.seller, r));
  Result<Trade> tr = f.ctx.trades.FindByReservationId(r);
  const Id t = tr.value.id;
  CHECK_OK(f.ctx.trade_svc.ConfirmDelivery(f.seller, t, 0, "西门"));
  // 48h 提醒买家（去重）。
  f.clock.Advance(48 * kHour + 1);
  Result<int> reminded = f.ctx.trade_svc.RemindUnreceived();
  CHECK_OK(reminded);
  CHECK(reminded.value == 1);
  CHECK(f.ctx.trade_svc.RemindUnreceived().value == 0);
  // 7天未收货 → 移交管理员，不自动完成（REQ-011）。
  f.clock.Advance(5 * kDay);
  Result<int> handed = f.ctx.trade_svc.HandoverToAdmin();
  CHECK_OK(handed);
  CHECK(handed.value == 1);
  tr = f.ctx.trades.FindById(t);
  CHECK(tr.value.status == TradeStatus::kAdminReview);
  CHECK(f.ctx.trade_svc.HandoverToAdmin().value == 0);  // 幂等
  Result<std::vector<Report>> reports =
      f.ctx.moderation_svc.ListReports(f.admin, true);
  CHECK_OK(reports);
  CHECK(reports.value.size() == 1);
  CHECK(reports.value[0].target_type == se::TargetType::kTrade);
}

void TestDisputeResolveComplete() {
  Fixture f;
  const Id p = f.NewOnSale("摄像头", 9000);
  const Id r = f.NewReservation(f.buyer, p);
  CHECK_OK(f.ctx.reservation_svc.ConfirmBySeller(f.seller, r));
  Result<Trade> tr = f.ctx.trades.FindByReservationId(r);
  const Id t = tr.value.id;
  CHECK_OK(f.ctx.trade_svc.ConfirmDelivery(f.seller, t, 0, "南门"));
  Result<Id> dispute =
      f.ctx.trade_svc.RaiseDispute(f.buyer, t, "货不对板");
  CHECK_OK(dispute);
  tr = f.ctx.trades.FindById(t);
  CHECK(tr.value.status == TradeStatus::kDisputed);
  // 重复纠纷拒绝（交易已 DISPUTED，状态校验拦截）。
  CHECK_ERR(f.ctx.trade_svc.RaiseDispute(f.buyer, t, "再来一次"),
            ErrorCode::kStateInvalid);
  // 外人不能发起纠纷。
  CHECK_ERR(f.ctx.trade_svc.RaiseDispute(f.buyer2, t, "路过"),
            ErrorCode::kPermissionDenied);
  // 上传证据（不强制）。
  CHECK_OK(f.ctx.trade_svc.UploadEvidence(f.buyer, t, "evidence/1.jpg",
                                          "实物照片"));
  Result<std::vector<se::Evidence>> ev =
      f.ctx.trade_svc.ListEvidence(f.buyer, t);
  CHECK_OK(ev);
  CHECK(ev.value.size() == 1);
  // 管理员裁决：线下已完成 → 成交。
  CHECK_OK(f.ctx.moderation_svc.ResolveTradeDispute(
      f.admin, dispute.value, true, "核实已线下交付"));
  tr = f.ctx.trades.FindById(t);
  CHECK(tr.value.status == TradeStatus::kCompleted);
  Result<Product> pr = f.ctx.products.FindById(p);
  CHECK(pr.value.status == ProductStatus::kSold);
  Result<Report> rep = f.ctx.reports.FindById(dispute.value);
  CHECK(rep.value.status == ReportStatus::kResolved);
}

void TestDisputeResolveCancel() {
  Fixture f;
  const Id p = f.NewOnSale("滑板", 16000);
  const Id r = f.NewReservation(f.buyer, p);
  CHECK_OK(f.ctx.reservation_svc.ConfirmBySeller(f.seller, r));
  Result<Trade> tr = f.ctx.trades.FindByReservationId(r);
  const Id t = tr.value.id;
  Result<Id> dispute =
      f.ctx.trade_svc.RaiseDispute(f.seller, t, "买家失联");
  CHECK_OK(dispute);
  CHECK_OK(f.ctx.moderation_svc.ResolveTradeDispute(
      f.admin, dispute.value, false, "买家违约，取消交易"));
  tr = f.ctx.trades.FindById(t);
  CHECK(tr.value.status == TradeStatus::kCancelled);
  Result<Reservation> rr = f.ctx.reservations.FindById(r);
  CHECK(rr.value.status == ReservationStatus::kCancelled);
  Result<Product> pr = f.ctx.products.FindById(p);
  CHECK(pr.value.status == ProductStatus::kOnSale);  // 回在售可再约
}

void TestPunishAndRestore() {
  Fixture f;
  // 处罚必须附原因与证据。
  CHECK_ERR(f.ctx.moderation_svc.Punish(f.admin, f.buyer,
                                        PenaltyType::kWarning, "", ""),
            ErrorCode::kInvalidInput);
  CHECK_OK(f.ctx.moderation_svc.Punish(f.admin, f.buyer,
                                       PenaltyType::kWarning, "言语不当",
                                       "举报#1"));
  // 封禁7天 → 登录拒绝。
  CHECK_OK(f.ctx.moderation_svc.Punish(f.admin, f.buyer,
                                       PenaltyType::kBan7d, "恶意取消",
                                       "举报#2"));
  CHECK_ERR(f.ctx.auth.Login("buyer1", "pass123"), ErrorCode::kBlocked);
  // 到期自动恢复（REQ-015）。
  f.clock.Advance(7 * kDay + 1);
  Result<int> restored = f.ctx.moderation_svc.RestoreIfExpired();
  CHECK_OK(restored);
  CHECK(restored.value >= 1);
  CHECK_OK(f.ctx.auth.Login("buyer1", "pass123"));
  // 永久封禁不可恢复。
  CHECK_OK(f.ctx.moderation_svc.Punish(f.admin, f.buyer2,
                                       PenaltyType::kBanPermanent,
                                       "严重违规", "举报#3"));
  f.clock.Advance(400 * kDay);
  f.ctx.moderation_svc.RestoreIfExpired();
  CHECK_ERR(f.ctx.auth.Login("buyer2", "pass123"), ErrorCode::kBlocked);
  // 不能处罚管理员。
  CHECK_ERR(f.ctx.moderation_svc.Punish(f.admin, f.admin,
                                        PenaltyType::kWarning, "x", "y"),
            ErrorCode::kPermissionDenied);
}

void TestPublishRestrict() {
  Fixture f;
  CHECK_OK(f.ctx.moderation_svc.Punish(f.admin, f.seller,
                                       PenaltyType::kPublishRestrict,
                                       "发布违规内容", "举报#9"));
  CHECK_ERR(f.ctx.product_svc.SaveDraft(f.seller, MakeForm("新书", 1000)),
            ErrorCode::kBlocked);
  f.clock.Advance(7 * kDay + 1);
  f.ctx.moderation_svc.RestoreIfExpired();
  CHECK_OK(f.ctx.product_svc.SaveDraft(f.seller, MakeForm("新书", 1000)));
}

void TestCategoryManagement() {
  Fixture f;
  Result<Id> c = f.ctx.moderation_svc.AddCategory(f.admin, "乐器", 0, 6);
  CHECK_OK(c);
  CHECK_ERR(f.ctx.moderation_svc.AddCategory(f.admin, "乐器", 0, 7),
            ErrorCode::kDuplicate);
  CHECK_ERR(f.ctx.moderation_svc.AddCategory(f.buyer, "非法", 0, 8),
            ErrorCode::kPermissionDenied);
  CHECK_OK(f.ctx.moderation_svc.UpdateCategory(f.admin, c.value, "乐器",
                                               false, 6));
  Result<Category> cr = f.ctx.categories.FindById(c.value);
  CHECK_OK(cr);
  CHECK(!cr.value.enabled);
}

void TestReportProductFlow() {
  Fixture f;
  const Id p = f.NewOnSale("涉嫌违规商品", 100);
  Report rep;
  rep.reporter_id = f.buyer;
  rep.target_type = se::TargetType::kProduct;
  rep.target_id = p;
  rep.reason = "疑似假货";
  rep.created_at = f.clock.Now();
  Result<Id> rid = f.ctx.reports.Insert(rep);
  CHECK_OK(rid);
  CHECK_OK(f.ctx.moderation_svc.StartInvestigation(f.admin, rid.value));
  CHECK_OK(f.ctx.product_svc.BanProduct(f.admin, p, "确认假货"));
  Result<Product> pr = f.ctx.products.FindById(p);
  CHECK(pr.value.status == ProductStatus::kBanned);
  CHECK_OK(f.ctx.moderation_svc.ResolveReport(f.admin, rid.value,
                                              "已下架并处罚卖家"));
  Result<Report> after = f.ctx.reports.FindById(rid.value);
  CHECK(after.value.status == ReportStatus::kResolved);
  // 举报人收到结果通知。
  Result<int> unread = f.ctx.notify.CountUnread(f.buyer);
  CHECK_OK(unread);
  CHECK(unread.value > 0);
}

void TestStatsAuditNotifications() {
  Fixture f;
  const Id p = f.NewOnSale("统计商品", 6600);
  const Id r = f.NewReservation(f.buyer, p);
  CHECK_OK(f.ctx.reservation_svc.ConfirmBySeller(f.seller, r));
  Result<Trade> tr = f.ctx.trades.FindByReservationId(r);
  CHECK_OK(f.ctx.trade_svc.ConfirmDelivery(f.seller, tr.value.id, 0, "北门"));
  CHECK_OK(f.ctx.trade_svc.ConfirmReceipt(f.buyer, tr.value.id));
  Result<se::AdminStats> admin_stats =
      f.ctx.stats_svc.AdminOverview(f.admin, 0);
  CHECK_OK(admin_stats);
  CHECK(admin_stats.value.users == 4);
  CHECK(admin_stats.value.trades_completed == 1);
  CHECK(admin_stats.value.revenue == 6600);
  // 审计日志可查且含关键操作。
  AuditQuery q;
  q.action = "CONFIRM_RECEIPT";
  Result<std::vector<se::AuditLog>> logs = f.ctx.audit.Query(f.admin, q);
  CHECK_OK(logs);
  CHECK(logs.value.size() == 1);
  // 通知已读流程。
  Result<std::vector<se::Notification>> ns =
      f.ctx.notify.List(f.buyer, true);
  CHECK_OK(ns);
  CHECK(!ns.value.empty());
  const Id nid = ns.value[0].id;
  CHECK_OK(f.ctx.notify.MarkRead(f.buyer, nid));
  Result<std::vector<se::Notification>> ns2 =
      f.ctx.notify.List(f.buyer, true);
  for (const se::Notification& n : ns2.value) CHECK(n.id != nid);
}

void TestSchedulerRunAll() {
  Fixture f;
  const Id p = f.NewOnSale("调度商品", 1000);
  f.NewReservation(f.buyer, p);
  f.clock.Advance(8 * kDay);  // 超过所有阈值
  se::SchedulerReport rep = f.ctx.scheduler.RunAll();
  CHECK(rep.reservations_expired == 1);
  // 再跑一遍全部为0（幂等）。
  se::SchedulerReport rep2 = f.ctx.scheduler.RunAll();
  CHECK(rep2.reservations_reminded == 0);
  CHECK(rep2.reservations_expired == 0);
  CHECK(rep2.receipts_reminded == 0);
  CHECK(rep2.trades_handed_over == 0);
}

}  // namespace

int main() {
  const std::vector<std::pair<std::string, std::function<void()>>> tests = {
      {"SHA256标准向量", TestSha256Vectors},
      {"密码加盐哈希", TestPasswordHash},
      {"时间工具(北京时间/闰年)", TestTimeTools},
      {"金额工具", TestMoneyTools},
      {"枚举解析大小写", TestEnumParse},
      {"商品状态机", TestProductStateMachine},
      {"预约状态机", TestReservationStateMachine},
      {"图片列表序列化", TestImagesJoinSplit},
      {"事务回滚", TestTransactionRollback},
      {"注册校验", TestRegisterValidation},
      {"登录失败锁定15分钟", TestLoginLockout},
      {"服务端权限校验", TestPermissionGuards},
      {"商品全生命周期", TestProductLifecycle},
      {"商品表单校验", TestProductValidation},
      {"搜索与价格区间", TestSearchFilters},
      {"关键信息修改重审", TestEditKeyInfoReReview},
      {"下架级联取消", TestOffShelfCascade},
      {"预约快照与去重", TestReserveSnapshotDuplicate},
      {"旧页面版本校验", TestReserveVersionStale},
      {"并发确认仅一人成功", TestConfirmExclusive},
      {"恶意取消滚动限制", TestCancelLimit},
      {"预约24h提醒72h失效", TestReservationTimeout},
      {"交易交付收货全流程", TestTradeHappyPath},
      {"48h提醒与7天移交", TestReceiptReminderAndHandover},
      {"纠纷裁决完成", TestDisputeResolveComplete},
      {"纠纷裁决取消", TestDisputeResolveCancel},
      {"处罚与到期恢复", TestPunishAndRestore},
      {"发布限制", TestPublishRestrict},
      {"分类管理", TestCategoryManagement},
      {"商品举报处理", TestReportProductFlow},
      {"统计审计通知", TestStatsAuditNotifications},
      {"调度器幂等", TestSchedulerRunAll},
  };
  for (const auto& test : tests) {
    g_current_test = test.first.c_str();
    const int before = g_failures;
    test.second();
    std::cout << (g_failures == before ? "[PASS] " : "[FAIL] ")
              << test.first << "\n";
  }
  std::cout << "\n==== 测试汇总: " << tests.size() << " 组, 断言 "
            << g_checks << " 条, 失败 " << g_failures << " 条 ====\n";
  return g_failures == 0 ? 0 : 1;
}
