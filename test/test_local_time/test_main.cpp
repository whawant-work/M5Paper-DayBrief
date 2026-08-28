#include <unity.h>

#include <cstdlib>
#include <ctime>
#include <string>

#include "local_time.h"

namespace {

class TimeZoneGuard {
 public:
  explicit TimeZoneGuard(const char* zone) {
    const char* current = std::getenv("TZ");
    if (current != nullptr) {
      previous_ = current;
      hadPrevious_ = true;
    }
    setenv("TZ", zone, 1);
    tzset();
  }

  ~TimeZoneGuard() {
    if (hadPrevious_) {
      setenv("TZ", previous_.c_str(), 1);
    } else {
      unsetenv("TZ");
    }
    tzset();
  }

 private:
  std::string previous_;
  bool hadPrevious_ = false;
};

int64_t localEpoch(int year, int month, int day, int hour = 0, int minute = 0,
                   int second = 0) {
  tm local{};
  local.tm_year = year - 1900;
  local.tm_mon = month - 1;
  local.tm_mday = day;
  local.tm_hour = hour;
  local.tm_min = minute;
  local.tm_sec = second;
  local.tm_isdst = -1;
  return static_cast<int64_t>(mktime(&local));
}

void assertLocalDateTime(int64_t epoch, int year, int month, int day, int hour,
                         int minute, int second) {
  const time_t value = static_cast<time_t>(epoch);
  tm local{};
  TEST_ASSERT_NOT_NULL(localtime_r(&value, &local));
  TEST_ASSERT_EQUAL_INT(year, local.tm_year + 1900);
  TEST_ASSERT_EQUAL_INT(month, local.tm_mon + 1);
  TEST_ASSERT_EQUAL_INT(day, local.tm_mday);
  TEST_ASSERT_EQUAL_INT(hour, local.tm_hour);
  TEST_ASSERT_EQUAL_INT(minute, local.tm_min);
  TEST_ASSERT_EQUAL_INT(second, local.tm_sec);
}

}  // namespace

void test_supported_epoch_boundaries_and_safe_failures() {
  TimeZoneGuard zone("KST-9");
  TEST_ASSERT_FALSE(calendar_core::isSupportedEpoch(1704067199));
  TEST_ASSERT_TRUE(calendar_core::isSupportedEpoch(1704067200));
  TEST_ASSERT_TRUE(calendar_core::isSupportedEpoch(2145916799));
  TEST_ASSERT_FALSE(calendar_core::isSupportedEpoch(2145916800));

  int64_t result = 77;
  TEST_ASSERT_FALSE(calendar_core::localDayStart(1704067199, result));
  TEST_ASSERT_EQUAL_INT64(77, result);
  TEST_ASSERT_FALSE(calendar_core::addLocalDays(2145916800, 1, result));
  TEST_ASSERT_FALSE(
      calendar_core::nextHalfHourBoundary(1704067199, result));
  const calendar_core::LocalDayBounds bounds =
      calendar_core::localDayBounds(2145916800);
  TEST_ASSERT_FALSE(bounds.valid);
  TEST_ASSERT_EQUAL_INT64(0, bounds.start);
  TEST_ASSERT_EQUAL_INT64(0, bounds.end);
  int32_t key = 55;
  TEST_ASSERT_FALSE(calendar_core::localDateKey(2145916800, key));
  TEST_ASSERT_EQUAL_INT32(55, key);
}

void test_recent_sync_window_boundary_and_future_sync() {
  TimeZoneGuard zone("KST-9");
  constexpr int64_t kWindow = 24 * 60 * 60;
  const int64_t last = 1704067200;
  TEST_ASSERT_TRUE(calendar_core::isRecentSync(last, last, kWindow));
  TEST_ASSERT_TRUE(
      calendar_core::isRecentSync(last + kWindow - 1, last, kWindow));
  TEST_ASSERT_FALSE(
      calendar_core::isRecentSync(last + kWindow, last, kWindow));
  TEST_ASSERT_FALSE(calendar_core::isRecentSync(last, last + 1, kWindow));
  TEST_ASSERT_FALSE(calendar_core::isRecentSync(last, last, 0));
}

void test_next_half_hour_boundaries() {
  TimeZoneGuard zone("KST-9");
  struct Case {
    int hour;
    int minute;
    int second;
    int expectedYear;
    int expectedMonth;
    int expectedDay;
    int expectedHour;
    int expectedMinute;
  };
  const Case cases[] = {
      {10, 29, 59, 2024, 5, 1, 10, 30},
      {10, 30, 0, 2024, 5, 1, 11, 0},
      {23, 59, 0, 2024, 5, 2, 0, 0},
  };
  for (const Case& item : cases) {
    int64_t boundary = 0;
    TEST_ASSERT_TRUE(calendar_core::nextHalfHourBoundary(
        localEpoch(2024, 5, 1, item.hour, item.minute, item.second),
        boundary));
    assertLocalDateTime(boundary, item.expectedYear, item.expectedMonth,
                        item.expectedDay, item.expectedHour,
                        item.expectedMinute, 0);
  }
}

void test_date_keys_bounds_and_calendar_date_movement() {
  TimeZoneGuard zone("KST-9");
  int64_t start = 0;
  TEST_ASSERT_TRUE(calendar_core::localDayStart(
      localEpoch(2024, 1, 31, 18, 45), start));
  assertLocalDateTime(start, 2024, 1, 31, 0, 0, 0);

  int32_t key = 0;
  TEST_ASSERT_TRUE(calendar_core::localDateKey(start, key));
  TEST_ASSERT_EQUAL_INT32(20240131, key);

  int64_t moved = 0;
  TEST_ASSERT_TRUE(calendar_core::addLocalDays(start, 1, moved));
  assertLocalDateTime(moved, 2024, 2, 1, 0, 0, 0);
  TEST_ASSERT_TRUE(calendar_core::addLocalDays(
      localEpoch(2024, 12, 31), 1, moved));
  assertLocalDateTime(moved, 2025, 1, 1, 0, 0, 0);
  TEST_ASSERT_TRUE(calendar_core::addLocalDays(
      localEpoch(2024, 2, 28), 1, moved));
  assertLocalDateTime(moved, 2024, 2, 29, 0, 0, 0);
  TEST_ASSERT_TRUE(calendar_core::addLocalDays(moved, 1, moved));
  assertLocalDateTime(moved, 2024, 3, 1, 0, 0, 0);

  const calendar_core::LocalDayBounds bounds =
      calendar_core::localDayBounds(localEpoch(2024, 2, 29, 12));
  TEST_ASSERT_TRUE(bounds.valid);
  assertLocalDateTime(bounds.start, 2024, 2, 29, 0, 0, 0);
  assertLocalDateTime(bounds.end, 2024, 3, 1, 0, 0, 0);
  TEST_ASSERT_EQUAL_INT64(24 * 60 * 60, bounds.end - bounds.start);
}

void test_new_york_spring_day_has_23_hours() {
  TimeZoneGuard zone("America/New_York");
  const calendar_core::LocalDayBounds bounds =
      calendar_core::localDayBounds(localEpoch(2024, 3, 10, 12));
  TEST_ASSERT_TRUE(bounds.valid);
  assertLocalDateTime(bounds.start, 2024, 3, 10, 0, 0, 0);
  assertLocalDateTime(bounds.end, 2024, 3, 11, 0, 0, 0);
  TEST_ASSERT_EQUAL_INT64(23 * 60 * 60, bounds.end - bounds.start);

  int64_t moved = 0;
  TEST_ASSERT_TRUE(calendar_core::addLocalDays(
      localEpoch(2024, 3, 9), 1, moved));
  assertLocalDateTime(moved, 2024, 3, 10, 0, 0, 0);
  TEST_ASSERT_TRUE(calendar_core::addLocalDays(moved, 1, moved));
  assertLocalDateTime(moved, 2024, 3, 11, 0, 0, 0);
}

void test_new_york_fall_day_has_25_hours() {
  TimeZoneGuard zone("America/New_York");
  const calendar_core::LocalDayBounds bounds =
      calendar_core::localDayBounds(localEpoch(2024, 11, 3, 12));
  TEST_ASSERT_TRUE(bounds.valid);
  assertLocalDateTime(bounds.start, 2024, 11, 3, 0, 0, 0);
  assertLocalDateTime(bounds.end, 2024, 11, 4, 0, 0, 0);
  TEST_ASSERT_EQUAL_INT64(25 * 60 * 60, bounds.end - bounds.start);

  int64_t moved = 0;
  TEST_ASSERT_TRUE(calendar_core::addLocalDays(
      localEpoch(2024, 11, 2), 1, moved));
  assertLocalDateTime(moved, 2024, 11, 3, 0, 0, 0);
  TEST_ASSERT_TRUE(calendar_core::addLocalDays(moved, 1, moved));
  assertLocalDateTime(moved, 2024, 11, 4, 0, 0, 0);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_supported_epoch_boundaries_and_safe_failures);
  RUN_TEST(test_recent_sync_window_boundary_and_future_sync);
  RUN_TEST(test_next_half_hour_boundaries);
  RUN_TEST(test_date_keys_bounds_and_calendar_date_movement);
  RUN_TEST(test_new_york_spring_day_has_23_hours);
  RUN_TEST(test_new_york_fall_day_has_25_hours);
  return UNITY_END();
}
