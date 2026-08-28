#pragma once

#include <algorithm>

namespace calendar_core {

inline int batteryLevelFromMillivolts(int millivolts) {
  return std::max(0, std::min(100, (millivolts - 3300) * 100 / 800));
}

}  // namespace calendar_core
