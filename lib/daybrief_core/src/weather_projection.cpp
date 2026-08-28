#include "weather_projection.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>

namespace daybrief_core {
namespace {

constexpr int64_t kSecondsPerDay = 86400;
constexpr int64_t kKstOffsetSeconds = 9 * 60 * 60;
constexpr int kBaseHours[] = {2, 5, 8, 11, 14, 17, 20, 23};

int64_t floorDiv(int64_t value, int64_t divisor) {
  int64_t result = value / divisor;
  if (value % divisor < 0) --result;
  return result;
}

int64_t daysFromCivil(int year, unsigned month, unsigned day) {
  year -= month <= 2;
  const int era = (year >= 0 ? year : year - 399) / 400;
  const unsigned yearOfEra = static_cast<unsigned>(year - era * 400);
  const unsigned dayOfYear =
      (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
  const unsigned dayOfEra =
      yearOfEra * 365 + yearOfEra / 4 - yearOfEra / 100 + dayOfYear;
  return era * 146097 + static_cast<int>(dayOfEra) - 719468;
}

void civilFromDays(int64_t days, int& year, unsigned& month, unsigned& day) {
  days += 719468;
  const int64_t era = (days >= 0 ? days : days - 146096) / 146097;
  const unsigned dayOfEra = static_cast<unsigned>(days - era * 146097);
  const unsigned yearOfEra =
      (dayOfEra - dayOfEra / 1460 + dayOfEra / 36524 -
       dayOfEra / 146096) /
      365;
  year = static_cast<int>(yearOfEra) + static_cast<int>(era) * 400;
  const unsigned dayOfYear =
      dayOfEra - (365 * yearOfEra + yearOfEra / 4 - yearOfEra / 100);
  const unsigned monthPrime = (5 * dayOfYear + 2) / 153;
  day = dayOfYear - (153 * monthPrime + 2) / 5 + 1;
  month = monthPrime + (monthPrime < 10 ? 3 : -9);
  year += month <= 2;
}

bool parseDayKey(int32_t key, int& year, unsigned& month, unsigned& day) {
  if (key < 10101 || key > 99991231) return false;
  year = key / 10000;
  month = static_cast<unsigned>((key / 100) % 100);
  day = static_cast<unsigned>(key % 100);
  if (month < 1 || month > 12 || day < 1 || day > 31) return false;
  const int64_t serial = daysFromCivil(year, month, day);
  int roundTripYear;
  unsigned roundTripMonth, roundTripDay;
  civilFromDays(serial, roundTripYear, roundTripMonth, roundTripDay);
  return year == roundTripYear && month == roundTripMonth &&
         day == roundTripDay;
}

int32_t keyFromDays(int64_t days) {
  int year;
  unsigned month, day;
  civilFromDays(days, year, month, day);
  return static_cast<int32_t>(year * 10000 + month * 100 + day);
}

bool parseDouble(const std::string& text, double& value) {
  if (text.empty()) return false;
  char* end = nullptr;
  value = std::strtod(text.c_str(), &end);
  return end == text.c_str() + text.size() && std::isfinite(value);
}

bool parseRounded(const std::string& text, int& value) {
  double parsed;
  if (!parseDouble(text, parsed) ||
      parsed < static_cast<double>(std::numeric_limits<int>::min()) ||
      parsed > static_cast<double>(std::numeric_limits<int>::max())) {
    return false;
  }
  value = static_cast<int>(std::lround(parsed));
  return true;
}

int eveningSlot(int forecastTime) {
  switch (forecastTime) {
    case 1900:
      return 0;
    case 2000:
      return 1;
    case 2100:
      return 2;
    default:
      return -1;
  }
}

struct Average {
  double sum = 0.0;
  int count = 0;

  void add(double value) {
    sum += value;
    ++count;
  }

  bool available() const { return count > 0; }
  double value() const { return sum / count; }
};

struct ConditionSlot {
  int sky = 0;
  int precipitation = 0;
  bool hasSky = false;
  bool hasPrecipitation = false;
};

bool isPrecipitationCondition(WeatherCondition condition) {
  return condition >= WeatherCondition::Rain &&
         condition <= WeatherCondition::SnowFlurry;
}

WeatherCondition conditionFromCodes(int precipitationType, int sky) {
  switch (precipitationType) {
    case 1:
      return WeatherCondition::Rain;
    case 2:
      return WeatherCondition::RainAndSnow;
    case 3:
      return WeatherCondition::Snow;
    case 4:
      return WeatherCondition::Shower;
    case 5:
      return WeatherCondition::Raindrops;
    case 6:
      return WeatherCondition::RaindropsAndSnow;
    case 7:
      return WeatherCondition::SnowFlurry;
    default:
      break;
  }
  switch (sky) {
    case 1:
      return WeatherCondition::Clear;
    case 3:
      return WeatherCondition::PartlyCloudy;
    case 4:
      return WeatherCondition::Overcast;
    default:
      return WeatherCondition::Unknown;
  }
}

WeatherCondition aggregateCondition(const ConditionSlot (&slots)[3]) {
  WeatherCondition hourly[3] = {};
  int counts[static_cast<int>(WeatherCondition::SnowFlurry) + 1] = {};
  int maximumCount = 0;
  for (int slot = 0; slot < 3; ++slot) {
    const int precipitation =
        slots[slot].hasPrecipitation ? slots[slot].precipitation : 0;
    const int sky = slots[slot].hasSky ? slots[slot].sky : 0;
    hourly[slot] = conditionFromCodes(precipitation, sky);
    if (hourly[slot] == WeatherCondition::Unknown) continue;
    const int index = static_cast<int>(hourly[slot]);
    maximumCount = std::max(maximumCount, ++counts[index]);
  }
  if (maximumCount == 0) return WeatherCondition::Unknown;

  bool precipitationWinsTie = false;
  for (int index = 1;
       index <= static_cast<int>(WeatherCondition::SnowFlurry); ++index) {
    const auto condition = static_cast<WeatherCondition>(index);
    if (counts[index] == maximumCount && isPrecipitationCondition(condition)) {
      precipitationWinsTie = true;
      break;
    }
  }

  // Prefer 20:00, then the equally distant earlier 19:00, then 21:00.
  constexpr int kSlotPreference[] = {1, 0, 2};
  for (int slot : kSlotPreference) {
    const WeatherCondition condition = hourly[slot];
    if (condition == WeatherCondition::Unknown ||
        counts[static_cast<int>(condition)] != maximumCount) {
      continue;
    }
    if (!precipitationWinsTie || isPrecipitationCondition(condition)) {
      return condition;
    }
  }
  return WeatherCondition::Unknown;
}

}  // namespace

bool isValidDayKey(int32_t dayKey) {
  int year;
  unsigned month, day;
  return parseDayKey(dayKey, year, month, day);
}

ForecastBase selectLatestForecastBase(int64_t nowEpoch,
                                       int safetyDelayMinutes) {
  ForecastBase result;
  if (safetyDelayMinutes < 0 ||
      nowEpoch < std::numeric_limits<int64_t>::min() + kKstOffsetSeconds) {
    return result;
  }
  const int64_t safeLocalEpoch =
      nowEpoch + kKstOffsetSeconds - safetyDelayMinutes * 60LL;
  int64_t localDays = floorDiv(safeLocalEpoch, kSecondsPerDay);
  const int minuteOfDay = static_cast<int>(
      safeLocalEpoch - localDays * kSecondsPerDay) / 60;

  int selectedHour = -1;
  for (int hour : kBaseHours) {
    if (hour * 60 <= minuteOfDay) selectedHour = hour;
  }
  if (selectedHour < 0) {
    --localDays;
    selectedHour = 23;
  }
  result.date = keyFromDays(localDays);
  result.time = selectedHour * 100;
  result.valid = isValidDayKey(result.date);
  return result;
}

ForecastBase selectEveningForecastBase(int64_t nowEpoch,
                                        int32_t requestedDayKey,
                                        int safetyDelayMinutes) {
  ForecastBase result =
      selectLatestForecastBase(nowEpoch, safetyDelayMinutes);
  if (result.valid && result.date == requestedDayKey && result.time > 1700) {
    // Later same-day publications can omit elapsed 19:00 and 20:00 slots.
    // The 17:00 publication is the latest one containing the full interval.
    result.time = 1700;
  }
  return result;
}

ProjectedWeather projectWeather(const std::vector<ForecastItem>& items,
                                 int32_t requestedDayKey) {
  ProjectedWeather result;
  if (!isValidDayKey(requestedDayKey)) return result;

  Average temperature;
  Average humidity;
  Average wind;
  bool hasTemperatureRange = false;
  double minimumTemperature = 0.0;
  double maximumTemperature = 0.0;
  int maximumPop = -1;
  ConditionSlot conditionSlots[3];

  for (const ForecastItem& item : items) {
    if (item.forecastDate != requestedDayKey) continue;
    const int slot = eveningSlot(item.forecastTime);
    if (slot < 0) continue;

    if (item.category == "TMP") {
      double parsed;
      if (parseDouble(item.value, parsed)) {
        temperature.add(parsed);
        if (!hasTemperatureRange) {
          minimumTemperature = maximumTemperature = parsed;
          hasTemperatureRange = true;
        } else {
          minimumTemperature = std::min(minimumTemperature, parsed);
          maximumTemperature = std::max(maximumTemperature, parsed);
        }
      }
    } else if (item.category == "SKY") {
      int parsed;
      if (parseRounded(item.value, parsed)) {
        conditionSlots[slot].sky = parsed;
        conditionSlots[slot].hasSky = true;
      }
    } else if (item.category == "PTY") {
      int parsed;
      if (parseRounded(item.value, parsed)) {
        conditionSlots[slot].precipitation = parsed;
        conditionSlots[slot].hasPrecipitation = true;
      }
    } else if (item.category == "POP") {
      int parsed;
      if (parseRounded(item.value, parsed)) {
        maximumPop = std::max(maximumPop, parsed);
      }
    } else if (item.category == "REH") {
      double parsed;
      if (parseDouble(item.value, parsed)) humidity.add(parsed);
    } else if (item.category == "WSD") {
      double parsed;
      if (parseDouble(item.value, parsed)) wind.add(parsed);
    }
  }

  if (temperature.available()) {
    result.temperatureC = static_cast<int>(std::lround(temperature.value()));
    result.hasTemperature = true;
  }
  if (hasTemperatureRange) {
    result.minimumTemperatureC =
        static_cast<int>(std::lround(minimumTemperature));
    result.maximumTemperatureC =
        static_cast<int>(std::lround(maximumTemperature));
    result.hasMinimumTemperature = true;
    result.hasMaximumTemperature = true;
  }
  if (maximumPop >= 0) {
    result.precipitationProbability = maximumPop;
    result.hasPrecipitationProbability = true;
  }
  if (humidity.available()) {
    result.humidityPercent = static_cast<int>(std::lround(humidity.value()));
    result.hasHumidity = true;
  }
  if (wind.available()) {
    result.windSpeedMs = wind.value();
    result.hasWindSpeed = true;
  }
  result.condition = aggregateCondition(conditionSlots);
  result.available = result.hasTemperature || result.hasMinimumTemperature ||
                     result.hasMaximumTemperature ||
                     result.hasPrecipitationProbability || result.hasHumidity ||
                     result.hasWindSpeed ||
                     result.condition != WeatherCondition::Unknown;
  return result;
}

}  // namespace daybrief_core
