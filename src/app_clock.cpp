#include "app_clock.h"

#include "app_config.h"
#include "local_time.h"

namespace app_clock {

void initializeTimeZone() {
  setenv("TZ", app_config::kTimeZone, 1);
  tzset();
}

bool isSupportedEpoch(time_t value) {
  return calendar_core::isSupportedEpoch(static_cast<int64_t>(value));
}

time_t localDayStart(time_t value) {
  int64_t start;
  return calendar_core::localDayStart(static_cast<int64_t>(value), start)
             ? static_cast<time_t>(start)
             : value;
}

time_t shiftLocalDayStart(time_t dayStart, int offset) {
  int64_t result;
  return calendar_core::addLocalDays(static_cast<int64_t>(dayStart), offset,
                                     result)
             ? static_cast<time_t>(result)
             : dayStart;
}

void localDayBounds(time_t value, time_t& resultStart, time_t& resultEnd) {
  const calendar_core::LocalDayBounds bounds =
      calendar_core::localDayBounds(static_cast<int64_t>(value));
  resultStart = bounds.valid ? static_cast<time_t>(bounds.start) : 0;
  resultEnd = bounds.valid ? static_cast<time_t>(bounds.end) : 0;
}

int32_t dayKey(time_t value) {
  int32_t key = 0;
  calendar_core::localDateKey(static_cast<int64_t>(value), key);
  return key;
}

String formatLocalTime(time_t value) {
  if (!isSupportedEpoch(value)) return "--:--";
  tm local{};
  if (localtime_r(&value, &local) == nullptr) return "--:--";
  char buffer[6];
  snprintf(buffer, sizeof(buffer), "%02d:%02d", local.tm_hour, local.tm_min);
  return String(buffer);
}

bool isRecentSync(time_t now, time_t lastSync) {
  return calendar_core::isRecentSync(
      static_cast<int64_t>(now), static_cast<int64_t>(lastSync),
      app_config::kRecentNtpWindowSeconds);
}

time_t nextHalfHour(time_t now) {
  int64_t boundary;
  return calendar_core::nextHalfHourBoundary(static_cast<int64_t>(now),
                                              boundary)
             ? static_cast<time_t>(boundary)
             : now + 30 * 60;
}

}  // namespace app_clock
