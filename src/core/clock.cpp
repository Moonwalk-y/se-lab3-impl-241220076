// Copyright 2026 Yin Yue (241220076). All rights reserved.
#include "se/core/clock.h"

#include <ctime>

namespace se {

Time SystemClock::Now() const {
  return static_cast<Time>(std::time(nullptr));
}

}  // namespace se
