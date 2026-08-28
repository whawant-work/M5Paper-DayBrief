#pragma once

#include <Arduino.h>

#include "daybrief_types.h"

class KmaWeatherClient {
 public:
  // dayKey is a KST calendar date in YYYYMMDD form. now is UTC epoch time and
  // determines the latest safely published KMA base time.
  WeatherFetchResult fetchDay(int32_t dayKey, time_t now);
};
