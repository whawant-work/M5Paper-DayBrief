#include "event_projection.h"

#include <algorithm>
#include <cstdint>
#include <ctime>

namespace calendar_core {
namespace {

bool localWallMinute(int64_t epoch, bool roundUp, int64_t& minute) {
  const time_t value = static_cast<time_t>(epoch);
  tm local{};
  if (static_cast<int64_t>(value) != epoch || localtime_r(&value, &local) == nullptr) {
    return false;
  }
  minute = local.tm_hour * 60 + local.tm_min;
  if (roundUp && local.tm_sec != 0) ++minute;
  return true;
}

}  // namespace

EventProjection projectEventToDay(int64_t eventStart, int64_t eventEnd,
                                  int64_t requestedDayStart,
                                  int64_t requestedDayEnd) {
  if (eventEnd <= eventStart || requestedDayEnd <= requestedDayStart ||
      eventStart >= requestedDayEnd || eventEnd <= requestedDayStart) {
    return {false, 0, 0, false, false};
  }

  const int64_t clippedStart = std::max(eventStart, requestedDayStart);
  const int64_t clippedEnd = std::min(eventEnd, requestedDayEnd);
  int64_t startMinute = 0;
  int64_t endMinute = 24 * 60;
  if ((clippedStart != requestedDayStart &&
       !localWallMinute(clippedStart, false, startMinute)) ||
      (clippedEnd != requestedDayEnd &&
       !localWallMinute(clippedEnd, true, endMinute))) {
    return {false, 0, 0, false, false};
  }
  endMinute = std::max(startMinute + 1, endMinute);

  return {true, startMinute, endMinute, eventStart < requestedDayStart,
          eventEnd > requestedDayEnd};
}

}  // namespace calendar_core
