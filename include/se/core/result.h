// Copyright 2026 Yin Yue (241220076). All rights reserved.
// 服务层统一返回模型：Status（无值操作）与 Result<T>（带值操作）。
// 错误码 + 中文消息，CLI 直接展示消息；调用方按错误码分支。
#ifndef SE_CORE_RESULT_H_
#define SE_CORE_RESULT_H_

#include <string>
#include <utility>

namespace se {

enum class ErrorCode {
  kOk = 0,
  kInvalidInput,     // 参数/格式非法
  kNotFound,         // 对象不存在
  kPermissionDenied,  // 越权（REQ-001/018 服务端强制校验）
  kConflict,         // 状态冲突/重复操作（幂等拒绝）
  kVersionStale,     // 旧页面版本校验失败（REQ-007/019）
  kBlocked,          // 封禁/限制生效中
  kLocked,           // 登录失败锁定
  kDuplicate,        // 唯一性冲突（重复用户名/重复预约）
  kStateInvalid,     // 状态机不允许的迁移
  kInternal,         // 数据库等内部错误
};

std::string ErrorCodeName(ErrorCode c);

struct Status {
  ErrorCode code = ErrorCode::kOk;
  std::string message;

  bool ok() const { return code == ErrorCode::kOk; }

  static Status Ok() { return Status(); }
  static Status Fail(ErrorCode c, const std::string& msg) {
    Status s;
    s.code = c;
    s.message = msg;
    return s;
  }
};

template <typename T>
struct Result {
  Status status;
  T value{};

  bool ok() const { return status.ok(); }

  static Result<T> Ok(T v) {
    Result<T> r;
    r.value = std::move(v);
    return r;
  }
  static Result<T> Fail(ErrorCode c, const std::string& msg) {
    Result<T> r;
    r.status = Status::Fail(c, msg);
    return r;
  }
};

}  // namespace se

#endif  // SE_CORE_RESULT_H_
