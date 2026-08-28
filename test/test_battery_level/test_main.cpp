#include <unity.h>

#include "battery_level.h"

void test_battery_level_clamps_below_empty() {
  TEST_ASSERT_EQUAL_INT(0, calendar_core::batteryLevelFromMillivolts(3000));
}

void test_battery_level_maps_known_points() {
  TEST_ASSERT_EQUAL_INT(0, calendar_core::batteryLevelFromMillivolts(3300));
  TEST_ASSERT_EQUAL_INT(50, calendar_core::batteryLevelFromMillivolts(3700));
  TEST_ASSERT_EQUAL_INT(100, calendar_core::batteryLevelFromMillivolts(4100));
}

void test_battery_level_clamps_above_full() {
  TEST_ASSERT_EQUAL_INT(100, calendar_core::batteryLevelFromMillivolts(4300));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_battery_level_clamps_below_empty);
  RUN_TEST(test_battery_level_maps_known_points);
  RUN_TEST(test_battery_level_clamps_above_full);
  return UNITY_END();
}
