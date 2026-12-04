// Copyright 2026 Yin Yue (241220076). All rights reserved.
// 可注入时钟：业务代码一律通过 Clock 取当前时间，
// 测试用 FakeClock 精确推进 24h/72h/48h/7天 等超时规则（REQ-010/011）。
#ifndef SE_CORE_CLOCK_H_
#define SE_CORE_CLOCK_H_

#include "se/domain/common.h"

namespace se {

class Clock {
 public:
  virtual ~Clock() = default;
  virtual Time Now() const = 0;
};

class SystemClock : public Clock {
 public:
  Time Now() const override;
};

class FakeClock : public Clock {
 public:
  explicit FakeClock(Time start) : now_(start) {}
  Time Now() const override { return now_; }
  void Advance(Time seconds) { now_ += seconds; }
  void Set(Time t) { now_ = t; }

 private:
  Time now_;
};

}  // namespace se

#endif  // SE_CORE_CLOCK_H_
