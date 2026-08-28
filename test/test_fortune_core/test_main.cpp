#include <unity.h>

#include <set>
#include <string>

#include "fortune_core.h"

using daybrief_core::GeneratedFortune;
using daybrief_core::generateFortune;
using daybrief_core::zodiacIndexForBirthYear;

void test_maps_all_twelve_zodiacs_from_birth_year() {
  const char* expected[] = {"쥐띠", "소띠", "호랑이띠", "토끼띠",
                            "용띠", "뱀띠", "말띠", "양띠",
                            "원숭이띠", "닭띠", "개띠", "돼지띠"};
  std::set<std::string> observed;
  for (int offset = 0; offset < 12; ++offset) {
    const GeneratedFortune fortune = generateFortune(20260825, 2020 + offset);
    TEST_ASSERT_EQUAL_INT(offset, zodiacIndexForBirthYear(2020 + offset));
    TEST_ASSERT_EQUAL_STRING(expected[offset], fortune.zodiac.c_str());
    TEST_ASSERT_FALSE(fortune.general.empty());
    TEST_ASSERT_FALSE(fortune.advice.empty());
    TEST_ASSERT_FALSE(fortune.luckyKeyword.empty());
    observed.insert(fortune.zodiac);
  }
  TEST_ASSERT_EQUAL_UINT32(12, observed.size());
}

void test_same_day_and_zodiac_are_deterministic() {
  const GeneratedFortune first = generateFortune(20260825, 1990);
  const GeneratedFortune second = generateFortune(20260825, 1990);
  TEST_ASSERT_EQUAL_STRING(first.zodiac.c_str(), second.zodiac.c_str());
  TEST_ASSERT_EQUAL_STRING(first.general.c_str(), second.general.c_str());
  TEST_ASSERT_EQUAL_STRING(first.advice.c_str(), second.advice.c_str());
  TEST_ASSERT_EQUAL_STRING(first.luckyKeyword.c_str(),
                           second.luckyKeyword.c_str());
}

void test_zodiac_cycle_handles_years_before_reference() {
  TEST_ASSERT_EQUAL_INT(zodiacIndexForBirthYear(2020),
                        zodiacIndexForBirthYear(2008));
  TEST_ASSERT_EQUAL_INT(11, zodiacIndexForBirthYear(3));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_maps_all_twelve_zodiacs_from_birth_year);
  RUN_TEST(test_same_day_and_zodiac_are_deterministic);
  RUN_TEST(test_zodiac_cycle_handles_years_before_reference);
  return UNITY_END();
}
