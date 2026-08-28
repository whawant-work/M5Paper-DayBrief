#include "local_time.h"

#include <ctime>
#include <limits>

namespace calendar_core {
namespace {

constexpr int64_t kMinimumValidTime = 1704067200;  // 2024-01-01 UTC
constexpr int64_t kMaximumValidTime = 2145916799;  // 2037-12-31 UTC

bool toTimeT(int64_t epoch, time_t& value) {
  value = static_cast<time_t>(epoch);
  return static_cast<int64_t>(value) == epoch;
}

bool toLocalTime(int64_t epoch, tm& local) {
  time_t value;
  return toTimeT(epoch, value) && localtime_r(&value, &local) != nullptr;
}

bool fromLocalTime(tm local, int64_t& epoch) {
  local.tm_isdst = -1;
  const time_t value = mktime(&local);
  if (value == static_cast<time_t>(-1)) return false;
  epoch = static_cast<int64_t>(value);
  return static_cast<time_t>(epoch) == value;
}

bool normalizedDayStart(int64_t epoch, int dayOffset, int64_t& start) {
  tm local{};
  if (!toLocalTime(epoch, local)) return false;
  if ((dayOffset > 0 &&
       local.tm_mday > std::numeric_limits<int>::max() - dayOffset) ||
      (dayOffset < 0 &&
       local.tm_mday < std::numeric_limits<int>::min() - dayOffset)) {
    return false;
  }
  local.tm_mday += dayOffset;
  local.tm_hour = 0;
  local.tm_min = 0;
  local.tm_sec = 0;
  return fromLocalTime(local, start);
}

}  // namespace

bool isSupportedEpoch(int64_t epoch) {
  return epoch >= kMinimumValidTime && epoch <= kMaximumValidTime;
}

bool localDayStart(int64_t epoch, int64_t& start) {
  return isSupportedEpoch(epoch) && normalizedDayStart(epoch, 0, start);
}

bool addLocalDays(int64_t dayStart, int offset, int64_t& result) {
  return isSupportedEpoch(dayStart) &&
         normalizedDayStart(dayStart, offset, result);
}

LocalDayBounds localDayBounds(int64_t epoch) {
  LocalDayBounds bounds{0, 0, false};
  if (!isSupportedEpoch(epoch) || !normalizedDayStart(epoch, 0, bounds.start) ||
      !normalizedDayStart(bounds.start, 1, bounds.end)) {
    return bounds;
  }
  bounds.valid = true;
  return bounds;
}

bool localDateKey(int64_t epoch, int32_t& key) {
  tm local{};
  if (!isSupportedEpoch(epoch) || !toLocalTime(epoch, local)) return false;
  key = static_cast<int32_t>((local.tm_year + 1900) * 10000 +
                             (local.tm_mon + 1) * 100 + local.tm_mday);
  return true;
}

bool isRecentSync(int64_t now, int64_t lastSync, int64_t window) {
  return window > 0 && isSupportedEpoch(now) &&
         isSupportedEpoch(lastSync) && now >= lastSync &&
         now - lastSync < window;
}

bool nextHalfHourBoundary(int64_t now, int64_t& boundary) {
  tm next{};
  if (!isSupportedEpoch(now) || !toLocalTime(now, next)) return false;
  if (next.tm_min < 30) {
    next.tm_min = 30;
  } else {
    ++next.tm_hour;
    next.tm_min = 0;
  }
  next.tm_sec = 0;
  if (!fromLocalTime(next, boundary)) return false;
  if (boundary <= now) boundary = now + 30 * 60;
  return true;
}

}  // namespace calendar_core
