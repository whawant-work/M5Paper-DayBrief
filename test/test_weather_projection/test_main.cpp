#include <unity.h>

#include <cstdint>
#include <vector>

#include "weather_projection.h"
#include "kma_gateway_error.h"

using daybrief_core::ForecastBase;
using daybrief_core::ForecastItem;
using daybrief_core::ProjectedWeather;
using daybrief_core::WeatherCondition;
using daybrief_core::KmaGatewayError;
using daybrief_core::parseKmaGatewayError;
using daybrief_core::projectWeather;
using daybrief_core::selectEveningForecastBase;
using daybrief_core::selectLatestForecastBase;

namespace {

// 2024-04-01 00:00 KST.
constexpr int64_t kLocalDayStartUtc = 1711897200;

void assertBase(int localHour, int localMinute, int32_t expectedDate,
                int expectedTime) {
  const int64_t now =
      kLocalDayStartUtc + localHour * 3600 + localMinute * 60;
  const ForecastBase base = selectLatestForecastBase(now);
  TEST_ASSERT_TRUE(base.valid);
  TEST_ASSERT_EQUAL_INT32(expectedDate, base.date);
  TEST_ASSERT_EQUAL_INT(expectedTime, base.time);
}

}  // namespace

void test_selects_latest_safely_published_base() {
  assertBase(0, 0, 20240331, 2300);
  assertBase(2, 14, 20240331, 2300);
  assertBase(2, 15, 20240401, 200);
  assertBase(5, 14, 20240401, 200);
  assertBase(5, 15, 20240401, 500);
  assertBase(23, 59, 20240401, 2300);
}

void test_selects_previous_day_across_month_and_leap_boundaries() {
  // 2024-03-01 01:00 KST is 2024-02-29 16:00 UTC.
  const ForecastBase leapBase =
      selectLatestForecastBase(1709222400);
  TEST_ASSERT_TRUE(leapBase.valid);
  TEST_ASSERT_EQUAL_INT32(20240229, leapBase.date);
  TEST_ASSERT_EQUAL_INT(2300, leapBase.time);
}

void test_caps_same_day_evening_base_at_1700() {
  const ForecastBase beforeEvening = selectEveningForecastBase(
      kLocalDayStartUtc + 17 * 3600 + 14 * 60, 20240401);
  TEST_ASSERT_EQUAL_INT32(20240401, beforeEvening.date);
  TEST_ASSERT_EQUAL_INT(1400, beforeEvening.time);

  const ForecastBase evening = selectEveningForecastBase(
      kLocalDayStartUtc + 20 * 3600 + 15 * 60, 20240401);
  TEST_ASSERT_EQUAL_INT32(20240401, evening.date);
  TEST_ASSERT_EQUAL_INT(1700, evening.time);

  const ForecastBase futureDay = selectEveningForecastBase(
      kLocalDayStartUtc + 20 * 3600 + 15 * 60, 20240402);
  TEST_ASSERT_EQUAL_INT32(20240401, futureDay.date);
  TEST_ASSERT_EQUAL_INT(2000, futureDay.time);
}

void test_projects_requested_day_from_1900_through_2100() {
  const std::vector<ForecastItem> items = {
      {"TMP", 20240401, 1800, "-20"}, {"TMP", 20240401, 1900, "9"},
      {"TMP", 20240401, 2000, "12"},  {"TMP", 20240401, 2100, "15"},
      {"TMP", 20240401, 2200, "40"},  {"TMN", 20240401, 600, "-5"},
      {"TMX", 20240401, 1500, "45"},  {"SKY", 20240401, 1900, "1"},
      {"SKY", 20240401, 2000, "4"},   {"SKY", 20240401, 2100, "1"},
      {"PTY", 20240401, 1900, "0"},   {"PTY", 20240401, 2000, "1"},
      {"PTY", 20240401, 2100, "0"},   {"POP", 20240401, 1800, "99"},
      {"POP", 20240401, 1900, "20"},  {"POP", 20240401, 2000, "70"},
      {"POP", 20240401, 2100, "30"},  {"REH", 20240401, 1900, "50"},
      {"REH", 20240401, 2000, "60"},  {"REH", 20240401, 2100, "70"},
      {"WSD", 20240401, 1900, "2"},   {"WSD", 20240401, 2000, "4"},
      {"WSD", 20240401, 2100, "6"},   {"TMP", 20240402, 2000, "99"},
  };
  const ProjectedWeather result = projectWeather(items, 20240401);
  TEST_ASSERT_TRUE(result.available);
  TEST_ASSERT_TRUE(result.hasTemperature);
  TEST_ASSERT_EQUAL_INT(12, result.temperatureC);
  TEST_ASSERT_EQUAL_INT(9, result.minimumTemperatureC);
  TEST_ASSERT_EQUAL_INT(15, result.maximumTemperatureC);
  TEST_ASSERT_EQUAL_INT(70, result.precipitationProbability);
  TEST_ASSERT_EQUAL_INT(60, result.humidityPercent);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 4.0f,
                           static_cast<float>(result.windSpeedMs));
  TEST_ASSERT_EQUAL(static_cast<int>(WeatherCondition::Clear),
                     static_cast<int>(result.condition));
}

void test_derives_average_and_range_from_valid_evening_temperatures() {
  const std::vector<ForecastItem> items = {
      {"TMP", 20240401, 1900, "7.4"},
      {"TMP", 20240401, 2100, "3.6"},
      {"TMN", 20240401, 600, "-10"},
      {"TMX", 20240401, 1500, "30"},
      {"SKY", 20240401, 2000, "3"},
  };
  const ProjectedWeather result = projectWeather(items, 20240401);
  TEST_ASSERT_TRUE(result.available);
  TEST_ASSERT_TRUE(result.hasTemperature);
  TEST_ASSERT_TRUE(result.hasMinimumTemperature);
  TEST_ASSERT_TRUE(result.hasMaximumTemperature);
  TEST_ASSERT_EQUAL_INT(6, result.temperatureC);
  TEST_ASSERT_EQUAL_INT(4, result.minimumTemperatureC);
  TEST_ASSERT_EQUAL_INT(7, result.maximumTemperatureC);
  TEST_ASSERT_EQUAL(static_cast<int>(WeatherCondition::PartlyCloudy),
                    static_cast<int>(result.condition));
}

void test_condition_tie_prefers_precipitation() {
  const std::vector<ForecastItem> items = {
      {"PTY", 20240401, 1900, "3"}, {"PTY", 20240401, 2000, "0"},
      {"SKY", 20240401, 2000, "4"}, {"PTY", 20240401, 2100, "0"},
      {"SKY", 20240401, 2100, "1"},
  };
  TEST_ASSERT_EQUAL(
      static_cast<int>(WeatherCondition::Snow),
      static_cast<int>(projectWeather(items, 20240401).condition));
}

void test_dry_condition_tie_prefers_time_nearest_2000() {
  const std::vector<ForecastItem> items = {
      {"SKY", 20240401, 1900, "3"}, {"SKY", 20240401, 2000, "4"},
      {"SKY", 20240401, 2100, "1"},
  };
  TEST_ASSERT_EQUAL(
      static_cast<int>(WeatherCondition::Overcast),
      static_cast<int>(projectWeather(items, 20240401).condition));
}

void test_returns_normal_unavailable_for_absent_or_invalid_day() {
  const std::vector<ForecastItem> items = {
      {"TMP", 20240401, 1800, "10"}, {"SKY", 20240401, 2200, "1"},
      {"POP", 20240401, 1800, "90"},
  };
  TEST_ASSERT_FALSE(projectWeather(items, 20240401).available);
  TEST_ASSERT_FALSE(projectWeather(items, 20240301).available);
  TEST_ASSERT_FALSE(projectWeather(items, 20240230).available);
}

void test_ignores_invalid_evening_samples_without_masking_valid_ones() {
  const std::vector<ForecastItem> items = {
      {"TMP", 20240401, 1900, "invalid"},
      {"TMP", 20240401, 2000, "10"},
      {"TMP", 20240401, 2100, "14"},
      {"REH", 20240401, 1900, "invalid"},
      {"REH", 20240401, 2000, "60"},
      {"WSD", 20240401, 1900, "invalid"},
      {"WSD", 20240401, 2100, "2.5"},
  };
  const ProjectedWeather result = projectWeather(items, 20240401);
  TEST_ASSERT_TRUE(result.available);
  TEST_ASSERT_EQUAL_INT(12, result.temperatureC);
  TEST_ASSERT_EQUAL_INT(10, result.minimumTemperatureC);
  TEST_ASSERT_EQUAL_INT(14, result.maximumTemperatureC);
  TEST_ASSERT_EQUAL_INT(60, result.humidityPercent);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 2.5f,
                           static_cast<float>(result.windSpeedMs));
}

void test_classifies_data_go_kr_gateway_errors() {
  TEST_ASSERT_EQUAL(
      static_cast<int>(KmaGatewayError::ExpiredServiceKey),
      static_cast<int>(parseKmaGatewayError(R"json({
        "OpenAPI_ServiceResponse":{"cmmMsgHeader":{
          "errMsg":"DEADLINE_HAS_EXPIRED_ERROR",
          "returnReasonCode":"31"}}})json")));
  TEST_ASSERT_EQUAL(
      static_cast<int>(KmaGatewayError::UnregisteredServiceKey),
      static_cast<int>(parseKmaGatewayError(
          "<returnReasonCode>30</returnReasonCode>")));
  TEST_ASSERT_EQUAL(
      static_cast<int>(KmaGatewayError::RateLimitExceeded),
      static_cast<int>(parseKmaGatewayError(
          "{\"returnReasonCode\": \"23\"}")));
  TEST_ASSERT_EQUAL(
      static_cast<int>(KmaGatewayError::Unknown),
      static_cast<int>(parseKmaGatewayError("unrelated response")));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_selects_latest_safely_published_base);
  RUN_TEST(test_selects_previous_day_across_month_and_leap_boundaries);
  RUN_TEST(test_caps_same_day_evening_base_at_1700);
  RUN_TEST(test_projects_requested_day_from_1900_through_2100);
  RUN_TEST(test_derives_average_and_range_from_valid_evening_temperatures);
  RUN_TEST(test_condition_tie_prefers_precipitation);
  RUN_TEST(test_dry_condition_tie_prefers_time_nearest_2000);
  RUN_TEST(test_returns_normal_unavailable_for_absent_or_invalid_day);
  RUN_TEST(test_ignores_invalid_evening_samples_without_masking_valid_ones);
  RUN_TEST(test_classifies_data_go_kr_gateway_errors);
  return UNITY_END();
}
