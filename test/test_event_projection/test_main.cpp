#include <unity.h>

#include <cstdint>
#include <cstdlib>
#include <ctime>

#include "event_projection.h"

using calendar_core::EventProjection;
using calendar_core::projectEventToDay;

namespace {

constexpr int64_t kDayStart = 1711929600;  // 2024-04-01 00:00:00 UTC
constexpr int64_t kDayEnd = kDayStart + 24 * 60 * 60;

void assertNoOverlap(const EventProjection& result) {
  TEST_ASSERT_FALSE(result.overlaps);
  TEST_ASSERT_EQUAL_INT64(0, result.clippedStartMinute);
  TEST_ASSERT_EQUAL_INT64(0, result.clippedEndMinute);
  TEST_ASSERT_FALSE(result.startsBeforeRequestedDay);
  TEST_ASSERT_FALSE(result.endsAfterRequestedDay);
}

}  // namespace

void test_projects_event_inside_day_with_floor_and_ceil() {
  const EventProjection result = projectEventToDay(
      kDayStart + 10 * 3600 + 30, kDayStart + 10 * 3600 + 61, kDayStart,
      kDayEnd);
  TEST_ASSERT_TRUE(result.overlaps);
  TEST_ASSERT_EQUAL_INT64(600, result.clippedStartMinute);
  TEST_ASSERT_EQUAL_INT64(602, result.clippedEndMinute);
  TEST_ASSERT_FALSE(result.startsBeforeRequestedDay);
  TEST_ASSERT_FALSE(result.endsAfterRequestedDay);
}

void test_keeps_event_that_finished_earlier_in_requested_day() {
  const EventProjection result = projectEventToDay(
      kDayStart + 8 * 3600, kDayStart + 9 * 3600, kDayStart, kDayEnd);
  TEST_ASSERT_TRUE(result.overlaps);
  TEST_ASSERT_EQUAL_INT64(8 * 60, result.clippedStartMinute);
  TEST_ASSERT_EQUAL_INT64(9 * 60, result.clippedEndMinute);
}

void test_clips_events_crossing_each_day_boundary() {
  struct Case {
    int64_t start;
    int64_t end;
    int64_t startMinute;
    int64_t endMinute;
    bool startsBefore;
    bool endsAfter;
  };
  const Case cases[] = {
      {kDayStart - 3600, kDayStart + 60, 0, 1, true, false},
      {kDayEnd - 60, kDayEnd + 3600, 1439, 1440, false, true},
      {kDayStart - 1, kDayEnd + 1, 0, 1440, true, true},
      {kDayStart, kDayEnd, 0, 1440, false, false},
  };
  for (const Case& item : cases) {
    const EventProjection result =
        projectEventToDay(item.start, item.end, kDayStart, kDayEnd);
    TEST_ASSERT_TRUE(result.overlaps);
    TEST_ASSERT_EQUAL_INT64(item.startMinute, result.clippedStartMinute);
    TEST_ASSERT_EQUAL_INT64(item.endMinute, result.clippedEndMinute);
    TEST_ASSERT_EQUAL(item.startsBefore, result.startsBeforeRequestedDay);
    TEST_ASSERT_EQUAL(item.endsAfter, result.endsAfterRequestedDay);
  }
}

void test_half_open_boundaries_do_not_overlap() {
  const EventProjection cases[] = {
      projectEventToDay(kDayStart - 60, kDayStart, kDayStart, kDayEnd),
      projectEventToDay(kDayEnd, kDayEnd + 60, kDayStart, kDayEnd),
      projectEventToDay(kDayStart - 120, kDayStart - 60, kDayStart, kDayEnd),
      projectEventToDay(kDayEnd + 60, kDayEnd + 120, kDayStart, kDayEnd),
  };
  for (const EventProjection& result : cases) assertNoOverlap(result);
}

void test_subminute_events_still_occupy_one_minute() {
  const EventProjection cases[] = {
      projectEventToDay(kDayStart, kDayStart + 1, kDayStart, kDayEnd),
      projectEventToDay(kDayStart + 60, kDayStart + 61, kDayStart, kDayEnd),
      projectEventToDay(kDayEnd - 1, kDayEnd, kDayStart, kDayEnd),
  };
  TEST_ASSERT_EQUAL_INT64(0, cases[0].clippedStartMinute);
  TEST_ASSERT_EQUAL_INT64(1, cases[0].clippedEndMinute);
  TEST_ASSERT_EQUAL_INT64(1, cases[1].clippedStartMinute);
  TEST_ASSERT_EQUAL_INT64(2, cases[1].clippedEndMinute);
  TEST_ASSERT_EQUAL_INT64(1439, cases[2].clippedStartMinute);
  TEST_ASSERT_EQUAL_INT64(1440, cases[2].clippedEndMinute);
}

void test_projects_daylight_saving_days_to_wall_clock_minutes() {
  setenv("TZ", "EST5EDT,M3.2.0/2,M11.1.0/2", 1);
  tzset();

  constexpr int64_t springStart = 1710046800;  // 2024-03-10 00:00 EST
  constexpr int64_t springEnd = 1710129600;    // 2024-03-11 00:00 EDT
  const EventProjection springEvent = projectEventToDay(
      1710052200, 1710055800, springStart, springEnd);  // 01:30 to 03:30
  TEST_ASSERT_TRUE(springEvent.overlaps);
  TEST_ASSERT_EQUAL_INT64(90, springEvent.clippedStartMinute);
  TEST_ASSERT_EQUAL_INT64(210, springEvent.clippedEndMinute);

  constexpr int64_t fallStart = 1730606400;  // 2024-11-03 00:00 EDT
  constexpr int64_t fallEnd = 1730696400;    // 2024-11-04 00:00 EST
  const EventProjection fallDay =
      projectEventToDay(fallStart, fallEnd, fallStart, fallEnd);
  TEST_ASSERT_TRUE(fallDay.overlaps);
  TEST_ASSERT_EQUAL_INT64(0, fallDay.clippedStartMinute);
  TEST_ASSERT_EQUAL_INT64(1440, fallDay.clippedEndMinute);

  const EventProjection repeatedHour = projectEventToDay(
      1730612700, 1730614500, fallStart, fallEnd);  // 01:45 EDT to 01:15 EST
  TEST_ASSERT_TRUE(repeatedHour.overlaps);
  TEST_ASSERT_EQUAL_INT64(105, repeatedHour.clippedStartMinute);
  TEST_ASSERT_EQUAL_INT64(106, repeatedHour.clippedEndMinute);

  setenv("TZ", "UTC0", 1);
  tzset();
}

void test_rejects_invalid_event_and_day_intervals() {
  const EventProjection cases[] = {
      projectEventToDay(kDayStart + 60, kDayStart + 60, kDayStart, kDayEnd),
      projectEventToDay(kDayStart + 120, kDayStart + 60, kDayStart, kDayEnd),
      projectEventToDay(kDayStart, kDayEnd, kDayStart, kDayStart),
      projectEventToDay(kDayStart, kDayEnd, kDayEnd, kDayStart),
  };
  for (const EventProjection& result : cases) assertNoOverlap(result);
}

int main(int, char**) {
  setenv("TZ", "UTC0", 1);
  tzset();
  UNITY_BEGIN();
  RUN_TEST(test_projects_event_inside_day_with_floor_and_ceil);
  RUN_TEST(test_keeps_event_that_finished_earlier_in_requested_day);
  RUN_TEST(test_clips_events_crossing_each_day_boundary);
  RUN_TEST(test_half_open_boundaries_do_not_overlap);
  RUN_TEST(test_subminute_events_still_occupy_one_minute);
  RUN_TEST(test_projects_daylight_saving_days_to_wall_clock_minutes);
  RUN_TEST(test_rejects_invalid_event_and_day_intervals);
  return UNITY_END();
}
