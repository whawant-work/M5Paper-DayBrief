#pragma once

#include <cstdint>

#include "daybrief_types.h"

class DayBriefCache {
 public:
  static constexpr uint16_t kDefaultRetentionDays = 90;

  // The partition contains disposable API caches, so an unreadable filesystem
  // is formatted once and remounted.
  bool begin();

  bool loadWeather(int32_t dayKey, WeatherFetchResult& result);
  bool saveWeather(const WeatherFetchResult& result);

  bool loadNews(time_t now, NewsFetchResult& result);
  bool saveNews(const NewsFetchResult& result);

  bool prune(int32_t referenceDayKey,
             uint16_t retentionDays = kDefaultRetentionDays);

 private:
  bool mounted_ = false;
};
