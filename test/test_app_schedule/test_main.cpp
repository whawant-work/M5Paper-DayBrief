#include <unity.h>

#include "app_schedule.h"

void test_retry_delays() {
  TEST_ASSERT_EQUAL_UINT16(15, app_schedule::retryDelayMinutes(0));
  TEST_ASSERT_EQUAL_UINT16(30, app_schedule::retryDelayMinutes(1));
  TEST_ASSERT_EQUAL_UINT16(60, app_schedule::retryDelayMinutes(2));
  TEST_ASSERT_EQUAL_UINT16(0, app_schedule::retryDelayMinutes(3));
}

void test_retry_before_periodic_wake() {
  const auto plan = app_schedule::nextWake(1000, 2800, 1900);
  TEST_ASSERT_EQUAL_INT64(1900, plan.epoch);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(app_schedule::WakeKind::Retry),
                        static_cast<int>(plan.kind));
}

void test_periodic_wake_before_retry() {
  const auto plan = app_schedule::nextWake(1000, 1900, 2800);
  TEST_ASSERT_EQUAL_INT64(1900, plan.epoch);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(app_schedule::WakeKind::Periodic),
                        static_cast<int>(plan.kind));
}

void test_overdue_retry_wakes_immediately() {
  const auto plan = app_schedule::nextWake(1000, 1900, 900);
  TEST_ASSERT_EQUAL_INT64(1001, plan.epoch);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(app_schedule::WakeKind::Retry),
                        static_cast<int>(plan.kind));
}

void test_no_retry_uses_periodic_wake() {
  const auto plan = app_schedule::nextWake(1000, 1900, 0);
  TEST_ASSERT_EQUAL_INT64(1900, plan.epoch);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(app_schedule::WakeKind::Periodic),
                        static_cast<int>(plan.kind));
}

void test_retry_wins_tie() {
  const auto plan = app_schedule::nextWake(1000, 1900, 1900);
  TEST_ASSERT_EQUAL_INT64(1900, plan.epoch);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(app_schedule::WakeKind::Retry),
                        static_cast<int>(plan.kind));
}

void test_past_periodic_wake_is_corrected() {
  const auto plan = app_schedule::nextWake(1000, 900, 0);
  TEST_ASSERT_EQUAL_INT64(1001, plan.epoch);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(app_schedule::WakeKind::Periodic),
                        static_cast<int>(plan.kind));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_retry_delays);
  RUN_TEST(test_retry_before_periodic_wake);
  RUN_TEST(test_periodic_wake_before_retry);
  RUN_TEST(test_overdue_retry_wakes_immediately);
  RUN_TEST(test_no_retry_uses_periodic_wake);
  RUN_TEST(test_retry_wins_tie);
  RUN_TEST(test_past_periodic_wake_is_corrected);
  return UNITY_END();
}
