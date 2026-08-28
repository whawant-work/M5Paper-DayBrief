#include <unity.h>

#include <cstdint>
#include <string>

#include "rfc3339.h"

using calendar_core::formatUtcRfc3339;
using calendar_core::parseRfc3339;

void test_parses_known_utc_instants() {
  struct Case {
    const char* text;
    int64_t epoch;
  };
  const Case cases[] = {
      {"1970-01-01T00:00:00Z", 0},
      {"1969-12-31T23:59:59Z", -1},
      {"2000-02-29T12:34:56Z", 951827696},
      {"2024-02-29T00:00:00Z", 1709164800},
      {"2400-02-29T00:00:00Z", 13574563200LL},
      {"9999-12-31T23:59:59Z", 253402300799LL},
      {"0001-01-01T00:00:00Z", -62135596800LL},
  };
  for (const Case& item : cases) {
    int64_t epoch = 123;
    TEST_ASSERT_TRUE_MESSAGE(parseRfc3339(item.text, epoch), item.text);
    TEST_ASSERT_EQUAL_INT64(item.epoch, epoch);
  }
}

void test_parses_offsets_and_normalizes_to_utc() {
  struct Case {
    const char* text;
    int64_t epoch;
  };
  const Case cases[] = {
      {"1970-01-01T09:00:00+09:00", 0},
      {"1969-12-31T19:00:00-05:00", 0},
      {"1970-01-01T23:59:00+23:59", 0},
      {"1970-01-01T00:00:00-23:59", 86340},
  };
  for (const Case& item : cases) {
    int64_t epoch = 0;
    TEST_ASSERT_TRUE_MESSAGE(parseRfc3339(item.text, epoch), item.text);
    TEST_ASSERT_EQUAL_INT64(item.epoch, epoch);
  }
}

void test_accepts_fractional_seconds_but_discards_fraction() {
  const char* cases[] = {
      "1970-01-01T00:00:00.0Z",
      "1970-01-01T00:00:00.123456789Z",
      "1970-01-01T09:00:00.999+09:00",
  };
  for (const char* text : cases) {
    int64_t epoch = -1;
    TEST_ASSERT_TRUE_MESSAGE(parseRfc3339(text, epoch), text);
    TEST_ASSERT_EQUAL_INT64(0, epoch);
  }
}

void test_rejects_invalid_calendar_dates() {
  const char* cases[] = {
      "0000-01-01T00:00:00Z", "2023-02-29T00:00:00Z",
      "1900-02-29T00:00:00Z", "2024-02-30T00:00:00Z",
      "2100-02-29T00:00:00Z",
      "2024-04-31T00:00:00Z", "2024-00-01T00:00:00Z",
      "2024-13-01T00:00:00Z", "2024-01-00T00:00:00Z",
  };
  for (const char* text : cases) {
    int64_t epoch = 77;
    TEST_ASSERT_FALSE_MESSAGE(parseRfc3339(text, epoch), text);
    TEST_ASSERT_EQUAL_INT64(77, epoch);
  }
}

void test_rejects_invalid_times_and_zones() {
  const char* cases[] = {
      "2024-01-01T24:00:00Z",      "2024-01-01T23:60:00Z",
      "2024-01-01T23:59:60Z",      "2024-01-01T00:00:00+24:00",
      "2024-01-01T00:00:00+00:60", "2024-01-01T00:00:00+0a:00",
      "2024-01-01T00:00:00*09:00", "2024-01-01T00:00:00+0900",
  };
  for (const char* text : cases) {
    int64_t epoch = 0;
    TEST_ASSERT_FALSE_MESSAGE(parseRfc3339(text, epoch), text);
  }
}

void test_rejects_noncanonical_syntax_fraction_and_trailing_data() {
  const char* cases[] = {
      "2024-01-01t00:00:00Z",       "2024-01-01 00:00:00Z",
      "2024-01-01T00:00:00z",       "2024-01-01T00:00:00",
      "2024-01-01T00:00:00.Z",      "2024-01-01T00:00:00Zjunk",
      "2024-01-01T00:00:00.1Zjunk", "+2024-01-01T00:00:00Z",
      "20240-01-01T00:00:00Z",      "2024-1-01T00:00:00Z",
  };
  for (const char* text : cases) {
    int64_t epoch = 0;
    TEST_ASSERT_FALSE_MESSAGE(parseRfc3339(text, epoch), text);
  }
}

void test_formats_utc_and_round_trips_supported_years() {
  struct Case {
    int64_t epoch;
    const char* text;
  };
  const Case cases[] = {
      {0, "1970-01-01T00:00:00Z"},
      {-1, "1969-12-31T23:59:59Z"},
      {951827696, "2000-02-29T12:34:56Z"},
      {-62135596800LL, "0001-01-01T00:00:00Z"},
      {253402300799LL, "9999-12-31T23:59:59Z"},
  };
  for (const Case& item : cases) {
    const std::string formatted = formatUtcRfc3339(item.epoch);
    TEST_ASSERT_EQUAL_STRING(item.text, formatted.c_str());
    int64_t parsed = 0;
    TEST_ASSERT_TRUE(parseRfc3339(formatted, parsed));
    TEST_ASSERT_EQUAL_INT64(item.epoch, parsed);
  }
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_parses_known_utc_instants);
  RUN_TEST(test_parses_offsets_and_normalizes_to_utc);
  RUN_TEST(test_accepts_fractional_seconds_but_discards_fraction);
  RUN_TEST(test_rejects_invalid_calendar_dates);
  RUN_TEST(test_rejects_invalid_times_and_zones);
  RUN_TEST(test_rejects_noncanonical_syntax_fraction_and_trailing_data);
  RUN_TEST(test_formats_utc_and_round_trips_supported_years);
  return UNITY_END();
}
