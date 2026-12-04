// Copyright 2026 Yin Yue (241220076). All rights reserved.
#include <string>

#include "se/core/result.h"

namespace se {

std::string ErrorCodeName(ErrorCode c) {
  switch (c) {
    case ErrorCode::kOk: return "OK";
    case ErrorCode::kInvalidInput: return "INVALID_INPUT";
    case ErrorCode::kNotFound: return "NOT_FOUND";
    case ErrorCode::kPermissionDenied: return "PERMISSION_DENIED";
    case ErrorCode::kConflict: return "CONFLICT";
    case ErrorCode::kVersionStale: return "VERSION_STALE";
    case ErrorCode::kBlocked: return "BLOCKED";
    case ErrorCode::kLocked: return "LOCKED";
    case ErrorCode::kDuplicate: return "DUPLICATE";
    case ErrorCode::kStateInvalid: return "STATE_INVALID";
    case ErrorCode::kInternal: return "INTERNAL";
  }
  return "UNKNOWN";
}

}  // namespace se
