// Copyright 2026 Yin Yue (241220076). All rights reserved.
#include <string>

#include "se/app/context.h"

#include "se/core/sha256.h"

namespace se {
namespace {

// 内置管理员（课程原型；生产环境应改为安全初始化流程）。
const char kAdminUsername[] = "admin";
const char kAdminPassword[] = "admin123";

Status SeedAdmin(UserRepository* users) {
  Result<int> count = users->Count();
  if (!count.ok()) return count.status;
  if (count.value > 0) return Status::Ok();
  User admin;
  admin.username = kAdminUsername;
  admin.salt = RandomSalt();
  admin.password_hash = HashPassword(admin.salt, kAdminPassword);
  admin.role = Role::kAdmin;
  Result<Id> id = users->Insert(admin);
  return id.status;
}

Status SeedCategories(CategoryRepository* categories) {
  Result<std::vector<Category>> list = categories->ListAll();
  if (!list.ok()) return list.status;
  if (!list.value.empty()) return Status::Ok();
  const char* names[] = {"数码产品", "图书教材", "生活用品",
                         "运动户外", "其他"};
  int order = 1;
  for (const char* name : names) {
    Category c;
    c.name = name;
    c.parent_id = 0;
    c.enabled = true;
    c.sort_order = order++;
    Result<Id> id = categories->Insert(c);
    if (!id.ok()) return id.status;
  }
  return Status::Ok();
}

}  // namespace

AppContext::AppContext(const std::string& db_path, Clock* external_clock)
    : db(db_path),
      clock(external_clock != nullptr ? external_clock : &system_clock),
      users(&db),
      categories(&db),
      products(&db),
      reservations(&db),
      trades(&db),
      reports(&db),
      penalties(&db),
      evidence(&db),
      notifications(&db),
      audit_logs(&db),
      audit(&users, &audit_logs, clock),
      notify(&notifications, clock),
      auth(&users, &audit, clock),
      product_svc(&products, &categories, &users, &reservations, &trades,
                  &notify, &audit, clock),
      search_svc(&products, &users),
      reservation_svc(&db, &reservations, &products, &users, &trades,
                      &notify, &audit, clock),
      trade_svc(&db, &trades, &reservations, &products, &users, &reports,
                &evidence, &notify, &audit, clock),
      moderation_svc(&users, &categories, &products, &reports, &penalties,
                     &trade_svc, &notify, &audit, clock),
      stats_svc(&users, &products, &trades, &reservations, &reports, clock),
      scheduler(&reservation_svc, &trade_svc, &moderation_svc, &audit,
                clock) {}

Status AppContext::Init() {
  if (!db.is_open()) {
    return Status::Fail(ErrorCode::kInternal,
                        "数据库打开失败: " + db.LastError());
  }
  Status s = InitSchema(&db);
  if (!s.ok()) return s;
  s = SeedAdmin(&users);
  if (!s.ok()) return s;
  return SeedCategories(&categories);
}

}  // namespace se
