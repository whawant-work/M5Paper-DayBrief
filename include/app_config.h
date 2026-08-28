#pragma once

#include <cstdint>
#include <ctime>

#if __has_include("secrets.h")
#include "secrets.h"
#endif

#if __has_include("google_oauth_secrets.h")
#include "google_oauth_secrets.h"
#endif

#ifndef WIFI_SSID
#define WIFI_SSID ""
#endif

#ifndef WIFI_PASSWORD
#define WIFI_PASSWORD ""
#endif

#ifndef GOOGLE_CLIENT_ID
#define GOOGLE_CLIENT_ID ""
#endif

#ifndef GOOGLE_CLIENT_SECRET
#define GOOGLE_CLIENT_SECRET ""
#endif

#ifndef GOOGLE_REFRESH_TOKEN
#define GOOGLE_REFRESH_TOKEN ""
#endif

#ifndef KMA_SERVICE_KEY
#define KMA_SERVICE_KEY ""
#endif

#ifndef WEATHER_NX
#define WEATHER_NX 60
#endif

#ifndef WEATHER_NY
#define WEATHER_NY 127
#endif

#ifndef WEATHER_LOCATION_NAME
#define WEATHER_LOCATION_NAME "서울"
#endif

#ifndef BIRTH_YEAR
#define BIRTH_YEAR 1990
#endif

namespace app_config {

// POSIX TZ and IANA TZ names. Both values must describe the same region.
static constexpr char kTimeZone[] = "KST-9";
static constexpr char kCalendarTimeZone[] = "Asia/Seoul";
static constexpr int kDailyRefreshHour = 6;
static constexpr int kTimelineStartMinute = 7 * 60;
static constexpr int kTimelineEndMinute = 20 * 60;
static constexpr int kIdleCpuMhz = 80;
static constexpr int kNetworkCpuMhz = 160;
static constexpr uint32_t kSerialBaud = 115200;
static constexpr uint32_t kInteractionTimeoutMs = 15 * 1000;
static constexpr uint32_t kButtonReleaseTimeoutMs = 2 * 1000;
static constexpr uint32_t kWiFiConnectTimeoutMs = 20 * 1000;
static constexpr uint32_t kNtpSyncTimeoutMs = 30 * 1000;
static constexpr time_t kRecentNtpWindowSeconds = 24 * 60 * 60;
static constexpr int kWeatherNx = WEATHER_NX;
static constexpr int kWeatherNy = WEATHER_NY;
static constexpr char kWeatherLocationName[] = WEATHER_LOCATION_NAME;
static constexpr int kBirthYear = BIRTH_YEAR;

static_assert(kDailyRefreshHour >= 0 && kDailyRefreshHour <= 23,
              "invalid daily refresh hour");
static_assert(kTimelineStartMinute >= 0,
              "timeline start must be non-negative");
static_assert(kTimelineStartMinute < kTimelineEndMinute,
              "timeline start must precede timeline end");
static_assert(kTimelineEndMinute <= 24 * 60,
              "timeline end must not exceed 24:00");
static_assert(kTimelineStartMinute % 60 == 0 &&
                  kTimelineEndMinute % 60 == 0,
              "timeline boundaries must be whole hours");

inline bool hasWiFiCredentials() {
  return WIFI_SSID[0] != '\0';
}

inline bool hasGoogleCredentials() {
  return GOOGLE_CLIENT_ID[0] != '\0' && GOOGLE_REFRESH_TOKEN[0] != '\0';
}

inline bool hasKmaServiceKey() {
  return KMA_SERVICE_KEY[0] != '\0';
}

}  // namespace app_config
