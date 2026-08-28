#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace daybrief_core {

struct ForecastBase {
  int32_t date = 0;
  int time = 0;
  bool valid = false;
};

struct ForecastItem {
  std::string category;
  int32_t forecastDate = 0;
  int forecastTime = 0;
  std::string value;
};

enum class WeatherCondition {
  Unknown,
  Clear,
  PartlyCloudy,
  Overcast,
  Rain,
  RainAndSnow,
  Snow,
  Shower,
  Raindrops,
  RaindropsAndSnow,
  SnowFlurry,
};

struct ProjectedWeather {
  bool available = false;
  bool hasTemperature = false;
  bool hasMinimumTemperature = false;
  bool hasMaximumTemperature = false;
  bool hasPrecipitationProbability = false;
  bool hasHumidity = false;
  bool hasWindSpeed = false;
  int temperatureC = 0;
  int minimumTemperatureC = 0;
  int maximumTemperatureC = 0;
  int precipitationProbability = 0;
  int humidityPercent = 0;
  double windSpeedMs = 0.0;
  WeatherCondition condition = WeatherCondition::Unknown;
};

bool isValidDayKey(int32_t dayKey);
ForecastBase selectLatestForecastBase(int64_t nowEpoch,
                                      int safetyDelayMinutes = 15);
ForecastBase selectEveningForecastBase(int64_t nowEpoch,
                                       int32_t requestedDayKey,
                                       int safetyDelayMinutes = 15);
ProjectedWeather projectWeather(const std::vector<ForecastItem>& items,
                                int32_t requestedDayKey);

}  // namespace daybrief_core
