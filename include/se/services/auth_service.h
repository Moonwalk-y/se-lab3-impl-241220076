// Copyright 2026 Yin Yue (241220076). All rights reserved.
// 认证与权限（对应 UML AuthService）。
// REQ-002：连续输错5次锁定15分钟；REQ-001：服务端强制权限校验。
#ifndef SE_SERVICES_AUTH_SERVICE_H_
#define SE_SERVICES_AUTH_SERVICE_H_

#include <string>

#include "se/core/clock.h"
#include "se/core/result.h"
#include "se/domain/entities.h"
#include "se/repo/user_repository.h"
#include "se/services/support_service.h"

namespace se {

// 权限小工具：管理员角色校验（前端隐藏按钮不构成安全边界）。
Status RequireAdminRole(const User& user);

class AuthService {
 public:
  AuthService(UserRepository* users, AuditLogService* audit, Clock* clock)
      : users_(users), audit_(audit), clock_(clock) {}

  // 注册（不允许注册管理员；管理员账号由初始化脚本内置）。
  Result<User> Register(const std::string& username,
                        const std::string& password, Role role);
  // 登录：封禁拒绝、锁定拒绝、密码错误计数。
  Result<User> Login(const std::string& username,
                     const std::string& password);
  Status Logout(Id actor_id);
  // 供 CLI 刷新当前用户（封禁/限制状态实时生效）。
  Result<User> CurrentUser(Id actor_id);

 private:
  UserRepository* users_;
  AuditLogService* audit_;
  Clock* clock_;
};

}  // namespace se

#endif  // SE_SERVICES_AUTH_SERVICE_H_
