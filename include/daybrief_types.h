#pragma once

#include <Arduino.h>

#include <cstdint>
#include <ctime>
#include <vector>

#include "weather_projection.h"

enum class SourceErrorKind {
  None,
  Transient,
  Authentication,
  Configuration,
  NonRetryable,
};

struct SourceMetadata {
  String sourceName;
  int32_t requestedDayKey = 0;
  time_t fetchedAt = 0;
  // A successful request can still have no data for the requested local day.
  bool available = false;
  // Runtime-only provenance; cache JSON deliberately does not persist it.
  bool fromCache = false;
};

struct WeatherSummary {
  int32_t dayKey = 0;
  String locationName;
  String condition;
  daybrief_core::WeatherCondition conditionKind =
      daybrief_core::WeatherCondition::Unknown;
  String baseDate;
  String baseTime;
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
  float windSpeedMs = 0.0f;
};

struct WeatherFetchResult {
  SourceMetadata metadata;
  WeatherSummary summary;
  SourceErrorKind errorKind = SourceErrorKind::None;
  String error;

  bool ok() const { return errorKind == SourceErrorKind::None; }
  bool retryable() const { return errorKind == SourceErrorKind::Transient; }
};

struct NewsHeadline {
  String title;
  String source;
  String guid;
  time_t publishedAt = 0;
};

struct NewsFetchResult {
  static constexpr size_t kMaximumHeadlines = 6;

  SourceMetadata metadata;
  // The client always enforces kMaximumHeadlines before returning.
  std::vector<NewsHeadline> headlines;
  SourceErrorKind errorKind = SourceErrorKind::None;
  String error;
  bool sourceItemsTruncated = false;
  bool partialTransientFailure = false;

  bool ok() const { return errorKind == SourceErrorKind::None; }
  bool retryable() const {
    return errorKind == SourceErrorKind::Transient || partialTransientFailure;
  }
};

struct Fortune {
  int32_t dayKey = 0;
  String zodiac;
  String general;
  String advice;
  String luckyKeyword;
};
