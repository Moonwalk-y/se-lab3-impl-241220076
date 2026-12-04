// Copyright 2026 Yin Yue (241220076). All rights reserved.
#include <string>

#include "se/services/auth_service.h"

#include "se/core/sha256.h"

namespace se {
namespace {

constexpr int kMaxLoginFails = 5;
constexpr Time kLockSeconds = 15 * 60;  // 15分钟
constexpr size_t kUsernameMin = 3;
constexpr size_t kUsernameMax = 20;
constexpr size_t kPasswordMin = 6;

bool ValidUsername(const std::string& s) {
  if (s.size() < kUsernameMin || s.size() > kUsernameMax) return false;
  for (char c : s) {
    const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                    (c >= '0' && c <= '9') || c == '_';
    if (!ok) return false;
  }
  return true;
}

}  // namespace

Status RequireAdminRole(const User& user) {
  if (user.role != Role::kAdmin) {
    return Status::Fail(ErrorCode::kPermissionDenied,
                        "需要管理员权限");
  }
  return Status::Ok();
}

Result<User> AuthService::Register(const std::string& username,
                                   const std::string& password,
                                   Role role) {
  if (!ValidUsername(username)) {
    return Result<User>::Fail(ErrorCode::kInvalidInput,
                              "用户名须为3-20位字母/数字/下划线");
  }
  if (password.size() < kPasswordMin) {
    return Result<User>::Fail(ErrorCode::kInvalidInput,
                              "密码至少6位");
  }
  if (role == Role::kAdmin) {
    return Result<User>::Fail(ErrorCode::kPermissionDenied,
                              "不允许注册管理员账号");
  }
  Result<User> exist = users_->FindByUsername(username);
  if (exist.ok()) {
    audit_->LogUser(0, "REGISTER", "USER", 0, OpResult::kFailure,
                    "用户名已存在: " + username);
    return Result<User>::Fail(ErrorCode::kDuplicate, "用户名已被注册");
  }
  User u;
  u.username = username;
  u.salt = RandomSalt();
  u.password_hash = HashPassword(u.salt, password);
  u.role = role;
  Result<Id> id = users_->Insert(u);
  if (!id.ok()) {
    return Result<User>::Fail(id.status.code, id.status.message);
  }
  u.id = id.value;
  audit_->LogUser(u.id, "REGISTER", "USER", u.id, OpResult::kSuccess,
                  "角色=" + ToString(role));
  return Result<User>::Ok(u);
}

Result<User> AuthService::Login(const std::string& username,
                                const std::string& password) {
  const Time now = clock_->Now();
  Result<User> r = users_->FindByUsername(username);
  if (!r.ok()) {
    audit_->LogUser(0, "LOGIN", "USER", 0, OpResult::kFailure,
                    "用户不存在: " + username);
    return Result<User>::Fail(ErrorCode::kInvalidInput,
                              "用户名或密码错误");
  }
  User u = r.value;
  if (u.lock_until > now) {
    const Time remain_min = (u.lock_until - now + 59) / 60;
    audit_->LogUser(u.id, "LOGIN", "USER", u.id, OpResult::kFailure,
                    "锁定期内尝试登录");
    return Result<User>::Fail(
        ErrorCode::kLocked,
        "账号已锁定，请" + std::to_string(remain_min) + "分钟后重试");
  }
  if (u.IsBanned(now)) {
    audit_->LogUser(u.id, "LOGIN", "USER", u.id, OpResult::kFailure,
                    "封禁账号尝试登录");
    const std::string until =
        u.ban_permanent ? "永久" : FormatTime(u.ban_until);
    return Result<User>::Fail(ErrorCode::kBlocked,
                              "账号已被封禁（至" + until + "）");
  }
  if (HashPassword(u.salt, password) != u.password_hash) {
    u.login_fail_count += 1;
    std::string detail = "密码错误，累计" +
                         std::to_string(u.login_fail_count) + "次";
    if (u.login_fail_count >= kMaxLoginFails) {
      u.lock_until = now + kLockSeconds;
      u.login_fail_count = 0;
      detail += "，触发锁定15分钟";
    }
    users_->Update(u);
    audit_->LogUser(u.id, "LOGIN", "USER", u.id, OpResult::kFailure,
                    detail);
    if (u.lock_until > now) {
      return Result<User>::Fail(ErrorCode::kLocked,
                                "连续输错5次，账号锁定15分钟");
    }
    return Result<User>::Fail(
        ErrorCode::kInvalidInput,
        "用户名或密码错误（剩余" +
            std::to_string(kMaxLoginFails - u.login_fail_count) +
            "次机会）");
  }
  u.login_fail_count = 0;
  u.lock_until = 0;
  users_->Update(u);
  audit_->LogUser(u.id, "LOGIN", "USER", u.id, OpResult::kSuccess, "");
  return Result<User>::Ok(u);
}

Status AuthService::Logout(Id actor_id) {
  audit_->LogUser(actor_id, "LOGOUT", "USER", actor_id,
                  OpResult::kSuccess, "");
  return Status::Ok();
}

Result<User> AuthService::CurrentUser(Id actor_id) {
  return users_->FindById(actor_id);
}

}  // namespace se
