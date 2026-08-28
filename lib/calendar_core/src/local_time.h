#pragma once

#include <cstdint>

namespace calendar_core {

struct LocalDayBounds {
  int64_t start;
  int64_t end;
  bool valid;
};

bool isSupportedEpoch(int64_t epoch);
bool localDayStart(int64_t epoch, int64_t& start);
bool addLocalDays(int64_t dayStart, int offset, int64_t& result);
LocalDayBounds localDayBounds(int64_t epoch);
bool localDateKey(int64_t epoch, int32_t& key);
bool isRecentSync(int64_t now, int64_t lastSync, int64_t window);
bool nextHalfHourBoundary(int64_t now, int64_t& boundary);

}  // namespace calendar_core
