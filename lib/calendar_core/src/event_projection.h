#pragma once

#include <cstdint>

namespace calendar_core {

struct EventProjection {
  bool overlaps;
  int64_t clippedStartMinute;
  int64_t clippedEndMinute;
  bool startsBeforeRequestedDay;
  bool endsAfterRequestedDay;
};

// Both intervals use [start, end) semantics. requestedDayStart and
// requestedDayEnd must be consecutive local midnight epochs. Projected
// minutes are local wall-clock positions, including on daylight-saving days.
// An event that ends in an earlier repeated fall-back hour is shown as a
// one-minute block at its start because a single wall-clock axis has no fold.
EventProjection projectEventToDay(int64_t eventStart, int64_t eventEnd,
                                  int64_t requestedDayStart,
                                  int64_t requestedDayEnd);

}  // namespace calendar_core
