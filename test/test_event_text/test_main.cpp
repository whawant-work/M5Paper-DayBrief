#include <unity.h>

#include "event_text.h"

using calendar_core::formatEventDetail;
using calendar_core::normalizeEventLocation;

void test_formats_title_and_location() {
  TEST_ASSERT_EQUAL_STRING("회의  [회의실 A]",
                           formatEventDetail("회의", "회의실 A").c_str());
}

void test_omits_missing_or_whitespace_only_location() {
  TEST_ASSERT_EQUAL_STRING("회의", formatEventDetail("회의", "").c_str());
  TEST_ASSERT_EQUAL_STRING("회의",
                           formatEventDetail("회의", " \r\n\t ").c_str());
}

void test_normalizes_multiline_location_and_title() {
  TEST_ASSERT_EQUAL_STRING(
      "주간 회의  [A동 3층 회의실]",
      formatEventDetail("주간\n회의", " A동\r\n 3층\t회의실 ").c_str());
}

void test_hides_url_locations_case_insensitively() {
  TEST_ASSERT_EQUAL_STRING(
      "회의", formatEventDetail("회의", "https://maps.example/place").c_str());
  TEST_ASSERT_EQUAL_STRING(
      "회의", formatEventDetail("회의", " HTTP://meet.example/room ").c_str());
  TEST_ASSERT_EQUAL_STRING(
      "회의", formatEventDetail("회의", "www.example.com/location").c_str());
}

void test_preserves_non_url_address() {
  TEST_ASSERT_EQUAL_STRING(
      "외근  [경기도 화성시 동탄대로 1]",
      formatEventDetail("외근", "경기도 화성시 동탄대로 1").c_str());
  TEST_ASSERT_EQUAL_STRING("Room: 201",
                           normalizeEventLocation("Room: 201").c_str());
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_formats_title_and_location);
  RUN_TEST(test_omits_missing_or_whitespace_only_location);
  RUN_TEST(test_normalizes_multiline_location_and_title);
  RUN_TEST(test_hides_url_locations_case_insensitively);
  RUN_TEST(test_preserves_non_url_address);
  return UNITY_END();
}
