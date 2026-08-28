#include "daybrief_app.h"

#include <Arduino.h>
#include <M5Unified.h>
#include <esp32-hal-cpu.h>

#include <algorithm>
#include <utility>

#include "app_clock.h"
#include "app_config.h"
#include "app_schedule.h"
#include "battery_level.h"
#include "connectivity.h"
#include "daybrief_cache.h"
#include "device_power.h"
#include "fortune_service.h"
#include "google_calendar_client.h"
#include "google_news_client.h"
#include "kma_weather_client.h"
#include "wheel_input.h"

namespace daybrief_app {
namespace {

constexpr time_t kMaximumRtcFallbackAgeSeconds = 7 * 24 * 60 * 60;

enum class RefreshReason {
  ColdBoot,
  Daily,
  Retry,
  Manual,
  ManualClean,
};

struct RefreshRequest {
  RefreshReason reason;
  InteractionState interactionState;
  int dayOffset;

  bool isManual() const {
    return reason == RefreshReason::Manual ||
           reason == RefreshReason::ManualClean;
  }
};

struct BriefingData {
  CalendarFetchResult calendar;
  WeatherFetchResult weather;
  NewsFetchResult news;
  Fortune fortune;
  time_t selectedDay = 0;
  bool transientSourceFailure = false;
  bool hasFreshRemoteData = false;

  bool hasTransientError() const {
    return transientSourceFailure || calendar.retryable() ||
           weather.retryable() || news.retryable();
  }
};

struct RefreshOutcome {
  bool transientSourceError = false;
  bool displayUpdated = false;
  time_t targetDay = 0;
};

calendar_core::LocalClockSnapshot localClockSnapshot(time_t now) {
  calendar_core::LocalClockSnapshot snapshot{};
  snapshot.nowEpoch = now;
  snapshot.supported = app_clock::isSupportedEpoch(now);
  if (snapshot.supported) {
    tm local{};
    localtime_r(&now, &local);
    snapshot.localHour = static_cast<uint8_t>(local.tm_hour);
    snapshot.localDateKey = app_clock::dayKey(now);
  }
  return snapshot;
}

BatteryStatus captureBatteryStatus(InteractionState interactionState) {
  const int voltageMv = M5.Power.getBatteryVoltage();
  const int level = voltageMv > 0
                        ? calendar_core::batteryLevelFromMillivolts(voltageMv)
                        : -1;
  return {level, voltageMv, app_clock::formatLocalTime(time(nullptr)),
          interactionState};
}

HeaderStatus buildHeaderModel(time_t selectedDay,
                              InteractionState interactionState,
                              time_t displayedFetchEpoch) {
  HeaderStatus header{};
  header.dateIsValid = app_clock::isSupportedEpoch(selectedDay);
  if (header.dateIsValid) localtime_r(&selectedDay, &header.localDate);
  header.scheduleUpdatedAt = app_clock::formatLocalTime(displayedFetchEpoch);
  header.battery = captureBatteryStatus(interactionState);
  return header;
}

CalendarFetchResult calendarError(CalendarErrorKind kind,
                                  const String& message) {
  CalendarFetchResult result;
  result.errorKind = kind;
  result.error = message;
  return result;
}

WeatherFetchResult weatherError(int32_t dayKey, SourceErrorKind kind,
                                const String& message) {
  WeatherFetchResult result;
  result.metadata.sourceName = "기상청 단기예보";
  result.metadata.requestedDayKey = dayKey;
  result.summary.dayKey = dayKey;
  result.summary.locationName = app_config::kWeatherLocationName;
  result.errorKind = kind;
  result.error = message;
  return result;
}

NewsFetchResult newsResult() {
  NewsFetchResult result;
  result.metadata.sourceName = "Google 뉴스 RSS";
  return result;
}

NewsFetchResult newsError(SourceErrorKind kind, const String& message) {
  NewsFetchResult result = newsResult();
  result.errorKind = kind;
  result.error = message;
  return result;
}

bool canUseRtcWithoutNtp(time_t now, int64_t lastNtpSyncEpoch) {
  return app_clock::isSupportedEpoch(now) &&
         app_clock::isSupportedEpoch(lastNtpSyncEpoch) &&
         now >= lastNtpSyncEpoch &&
         now - lastNtpSyncEpoch <= kMaximumRtcFallbackAgeSeconds;
}

bool beginNetworkSession(calendar_core::RetainedAppState& state,
                         String& error) {
  if (!app_config::hasWiFiCredentials()) {
    error = "WiFi 설정이 없습니다.";
    return false;
  }
  if (!connectivity::connectWiFi(error)) return false;

  const time_t beforeSync = time(nullptr);
  const bool ntpIsDue =
      !app_clock::isRecentSync(beforeSync, state.lastNtpSyncEpoch);
  time_t lastNtpSync = static_cast<time_t>(state.lastNtpSyncEpoch);
  const bool ntpSucceeded =
      !ntpIsDue || connectivity::synchronizeClock(lastNtpSync, error);
  if (ntpSucceeded && ntpIsDue) state.lastNtpSyncEpoch = lastNtpSync;
  if (ntpSucceeded) return true;
  if (canUseRtcWithoutNtp(beforeSync, state.lastNtpSyncEpoch)) {
    Serial.println("NTP failed; continuing with recently synchronized RTC.");
    return true;
  }
  return false;
}

time_t selectedDayForRequest(const calendar_core::RetainedAppState& state,
                             const RefreshRequest& request, time_t now) {
  if (request.reason == RefreshReason::Retry &&
      state.retryOperation == calendar_core::RetryOperation::Briefing &&
      app_clock::isSupportedEpoch(state.briefingTargetDayStartEpoch)) {
    return static_cast<time_t>(state.briefingTargetDayStartEpoch);
  }
  if (!request.isManual()) {
    return app_clock::isSupportedEpoch(now) ? app_clock::localDayStart(now) : 0;
  }
  time_t selected = static_cast<time_t>(state.selectedDayStartEpoch);
  if (!app_clock::isSupportedEpoch(selected)) {
    if (!app_clock::isSupportedEpoch(now)) return 0;
    selected = app_clock::localDayStart(now);
  }
  if (request.dayOffset != 0) {
    selected = app_clock::shiftLocalDayStart(selected, request.dayOffset);
  }
  return selected;
}

BriefingData fetchBriefingData(
    GoogleCalendarClient& calendarClient, DayBriefCache& cache,
    calendar_core::RetainedAppState& state, const RefreshRequest& request) {
  BriefingData data;
  const bool cacheMounted = cache.begin();
  if (!cacheMounted) {
    Serial.println("LittleFS cache mount failed; continuing with live sources.");
  }

  device_power::setDisplayStandby(true);
  setCpuFrequencyMhz(app_config::kNetworkCpuMhz);
  String networkError;
  const bool networkUsable = beginNetworkSession(state, networkError);
  data.transientSourceFailure =
      !networkUsable && app_config::hasWiFiCredentials();
  const time_t now = time(nullptr);
  data.selectedDay = selectedDayForRequest(state, request, now);
  if (!app_clock::isSupportedEpoch(data.selectedDay)) {
    data.calendar = calendarError(CalendarErrorKind::Transient,
                                  "현재 날짜를 확인하지 못했습니다.");
    connectivity::shutdownWiFiAndSntp();
    device_power::setDisplayStandby(false);
    return data;
  }

  const int32_t selectedDayKey = app_clock::dayKey(data.selectedDay);
  const int32_t todayKey = app_clock::dayKey(now);
  data.fortune = FortuneService().forDay(selectedDayKey);

  WeatherFetchResult cachedWeather;
  const bool hasCachedWeather =
      cacheMounted && cache.loadWeather(selectedDayKey, cachedWeather);
  NewsFetchResult cachedNews;
  const bool hasCachedNews =
      cacheMounted && cache.loadNews(now, cachedNews);

  if (!app_config::hasGoogleCredentials()) {
    data.calendar = calendarError(CalendarErrorKind::Configuration,
                                  "Google 인증 정보가 없습니다.");
  } else if (!networkUsable) {
    data.calendar = calendarError(
        app_config::hasWiFiCredentials() ? CalendarErrorKind::Transient
                                         : CalendarErrorKind::Configuration,
        networkError);
  } else {
    time_t dayStart = 0;
    time_t dayEnd = 0;
    app_clock::localDayBounds(data.selectedDay, dayStart, dayEnd);
    data.calendar = calendarClient.fetchDay(dayStart, dayEnd);
    data.hasFreshRemoteData = data.calendar.ok();
  }

  if (selectedDayKey < todayKey && hasCachedWeather) {
    data.weather = std::move(cachedWeather);
  } else if (!app_config::hasKmaServiceKey()) {
    data.weather = weatherError(selectedDayKey, SourceErrorKind::Configuration,
                                "KMA_SERVICE_KEY가 설정되지 않았습니다.");
  } else if (!networkUsable) {
    data.weather = hasCachedWeather
                       ? std::move(cachedWeather)
                       : weatherError(selectedDayKey,
                                      app_config::hasWiFiCredentials()
                                          ? SourceErrorKind::Transient
                                          : SourceErrorKind::Configuration,
                                      networkError);
  } else {
    data.weather = KmaWeatherClient().fetchDay(selectedDayKey, now);
    data.hasFreshRemoteData = data.hasFreshRemoteData || data.weather.ok();
    data.transientSourceFailure =
        data.transientSourceFailure || data.weather.retryable();
    if (data.weather.ok() && data.weather.metadata.available) {
      if (cacheMounted && !cache.saveWeather(data.weather)) {
        Serial.println("Weather cache save failed.");
      }
    } else if (!data.weather.ok() && hasCachedWeather) {
      data.weather = std::move(cachedWeather);
    }
  }

  if (!networkUsable) {
    data.news = hasCachedNews
                    ? std::move(cachedNews)
                    : newsError(app_config::hasWiFiCredentials()
                                    ? SourceErrorKind::Transient
                                    : SourceErrorKind::Configuration,
                                networkError);
  } else {
    NewsFetchResult freshNews = GoogleNewsClient().fetchLatest(now);
    data.hasFreshRemoteData = data.hasFreshRemoteData || freshNews.ok();
    data.transientSourceFailure =
        data.transientSourceFailure || freshNews.retryable();
    if (freshNews.ok()) {
      data.news = std::move(freshNews);
      if (data.news.metadata.available && cacheMounted &&
          !cache.saveNews(data.news)) {
        Serial.println("News cache save failed.");
      }
    } else if (hasCachedNews) {
      data.news = std::move(cachedNews);
    } else {
      data.news = std::move(freshNews);
    }
  }

  connectivity::shutdownWiFiAndSntp();
  device_power::setDisplayStandby(false);
  if (cacheMounted) cache.prune(todayKey);
  return data;
}

FullRefreshMode fullRefreshMode(RefreshReason reason) {
  return reason == RefreshReason::ColdBoot || reason == RefreshReason::Daily ||
                 reason == RefreshReason::ManualClean
             ? FullRefreshMode::Clean
             : FullRefreshMode::Quality;
}

RefreshOutcome runBriefingRefresh(
    DayBriefRenderer& renderer, GoogleCalendarClient& client,
    DayBriefCache& cache, calendar_core::RetainedAppState& state,
    const RefreshRequest& request) {
  BriefingData data =
      fetchBriefingData(client, cache, state, request);
  const time_t attemptEpoch = time(nullptr);
  setCpuFrequencyMhz(app_config::kIdleCpuMhz);

  bool displayUpdated = false;
  if (app_clock::isSupportedEpoch(data.selectedDay)) {
    const time_t displayedFetchEpoch =
        data.hasFreshRemoteData
            ? attemptEpoch
            : static_cast<time_t>(state.lastDisplayedCalendarEpoch);
    const HeaderStatus header = buildHeaderModel(
        data.selectedDay, request.interactionState, displayedFetchEpoch);
    displayUpdated = renderer.showBriefing(
        data.calendar, data.weather, data.news, data.fortune, header,
        fullRefreshMode(request.reason));
    if (!displayUpdated) {
      Serial.println("Retrying the same DayBrief frame without network.");
      displayUpdated = renderer.showBriefing(
          data.calendar, data.weather, data.news, data.fortune, header,
          fullRefreshMode(request.reason));
    }
  } else {
    const time_t previousDay =
        static_cast<time_t>(state.selectedDayStartEpoch);
    displayUpdated = renderer.showError(
        "현재 날짜를 확인하지 못했습니다.",
        buildHeaderModel(previousDay, request.interactionState,
                         static_cast<time_t>(
                             state.lastDisplayedCalendarEpoch)),
        fullRefreshMode(request.reason));
  }

  if (displayUpdated && app_clock::isSupportedEpoch(data.selectedDay)) {
    state.selectedDayStartEpoch = data.selectedDay;
    if (data.hasFreshRemoteData) {
      state.lastDisplayedCalendarEpoch = attemptEpoch;
    }
  }
  return {data.hasTransientError(), displayUpdated, data.selectedDay};
}

bool updateInteractionMarker(DayBriefRenderer& renderer,
                             InteractionState interactionState) {
  const bool updated = renderer.updateBatteryStatus(
      captureBatteryStatus(interactionState), PartialRefreshMode::Quality);
  if (!updated) Serial.println("Interaction marker update failed.");
  return updated;
}

const char* wheelWaitStatusName(WheelWaitStatus status) {
  switch (status) {
    case WheelWaitStatus::Action:
      return "action";
    case WheelWaitStatus::Timeout:
      return "timeout";
    case WheelWaitStatus::StuckButton:
      return "stuck button";
    case WheelWaitStatus::SetupError:
      return "sleep setup error";
  }
  return "unknown";
}

[[noreturn]] void restartPendingRelativeRetry(
    calendar_core::RetainedAppState& state) {
  const uint8_t delayIndex = state.retryAttemptCount - 1;
  const uint16_t delayMinutes = app_schedule::retryDelayMinutes(delayIndex);
  state.retryDueEpoch = 0;
  state.plannedTimerWake = calendar_core::TimerWakePurpose::Retry;
  calendar_core::sealRetainedState(state);
  Serial.printf("Restarting pending retry timer for %u minutes.\n",
                delayMinutes);
  device_power::enterDeepSleep(
      static_cast<uint64_t>(delayMinutes) * 60ULL * 1000000ULL);
}

[[noreturn]] void sleepAfterSchedulingRetry(
    calendar_core::RetainedAppState& state) {
  const uint16_t delayMinutes =
      app_schedule::retryDelayMinutes(state.retryAttemptCount);
  const time_t now = time(nullptr);
  if (delayMinutes != 0 && calendar_core::scheduleRetry(
                               state, now, delayMinutes * 60LL)) {
    Serial.printf("Retry %u/%u in %u minutes.\n", state.retryAttemptCount,
                  app_schedule::maximumRetryCount(), delayMinutes);
    sleepUntilNextWake(state, now);
  }
  if (delayMinutes != 0 && calendar_core::scheduleRelativeRetry(state)) {
    calendar_core::sealRetainedState(state);
    device_power::enterDeepSleep(
        static_cast<uint64_t>(delayMinutes) * 60ULL * 1000000ULL);
  }
  sleepUntilNextWake(state, now);
}

void prepareBriefingRetry(calendar_core::RetainedAppState& state,
                          time_t targetDay) {
  if (state.retryOperation != calendar_core::RetryOperation::Briefing) {
    calendar_core::clearRetry(state);
  }
  state.retryOperation = calendar_core::RetryOperation::Briefing;
  state.briefingTargetDayStartEpoch =
      app_clock::isSupportedEpoch(targetDay) ? targetDay : 0;
}

}  // namespace

bool isDailyRefreshDue(const calendar_core::RetainedAppState& state,
                       time_t now) {
  return calendar_core::isDailyRefreshDue(
      state, localClockSnapshot(now), app_config::kDailyRefreshHour);
}

bool updatePeriodicBattery(DayBriefRenderer& renderer) {
  const BatteryStatus battery = captureBatteryStatus(InteractionState::Idle);
  Serial.printf("Periodic battery: %d%%, %d mV, %s\n", battery.level,
                battery.voltageMv, battery.updatedAt.c_str());
  return renderer.updateBatteryStatus(battery, PartialRefreshMode::Quality);
}

[[noreturn]] void sleepUntilNextWake(
    calendar_core::RetainedAppState& state, time_t now) {
  const bool pendingRetryWithoutUsableDeadline =
      state.retryAttemptCount > 0 &&
      (state.retryDueEpoch == 0 || !app_clock::isSupportedEpoch(now));
  if (pendingRetryWithoutUsableDeadline) restartPendingRelativeRetry(state);

  const app_schedule::WakePlan plan = app_schedule::nextWake(
      now, app_clock::nextHalfHour(now), state.retryDueEpoch);
  switch (plan.kind) {
    case app_schedule::WakeKind::Retry:
      state.plannedTimerWake = calendar_core::TimerWakePurpose::Retry;
      break;
    case app_schedule::WakeKind::Periodic:
      state.plannedTimerWake = calendar_core::TimerWakePurpose::Periodic;
      break;
  }
  calendar_core::sealRetainedState(state);

  const time_t sleepStart = time(nullptr);
  const int64_t remainingSeconds =
      std::max<int64_t>(1, plan.epoch - sleepStart);
  device_power::enterDeepSleep(
      static_cast<uint64_t>(remainingSeconds) * 1000000ULL);
}

[[noreturn]] void runAutomaticRefresh(
    DayBriefRenderer& renderer, calendar_core::RetainedAppState& state,
    AutomaticRefreshReason reason, bool periodicBatteryDue) {
  if (reason == AutomaticRefreshReason::Daily) {
    // A new daily cycle supersedes any older retry and owns a fresh sequence.
    calendar_core::clearRetry(state);
    calendar_core::recordDailyRefreshAttempt(
        state, localClockSnapshot(time(nullptr)),
        app_config::kDailyRefreshHour);
  }
  GoogleCalendarClient client;
  DayBriefCache cache;
  const RefreshReason requestReason =
      reason == AutomaticRefreshReason::ColdBoot
          ? RefreshReason::ColdBoot
          : reason == AutomaticRefreshReason::Daily ? RefreshReason::Daily
                                                     : RefreshReason::Retry;
  const RefreshOutcome outcome = runBriefingRefresh(
      renderer, client, cache, state,
      {requestReason, InteractionState::Idle, 0});
  const time_t now = time(nullptr);
  if (!outcome.displayUpdated) {
    if (!updatePeriodicBattery(renderer)) {
      Serial.println("Battery fallback update failed after full render error.");
    }
  } else if (periodicBatteryDue) {
    Serial.println("Full briefing render included periodic battery status.");
  }

  const bool retryable =
      outcome.transientSourceError || !outcome.displayUpdated;
  if (retryable &&
      state.retryAttemptCount < app_schedule::maximumRetryCount()) {
    prepareBriefingRetry(state, outcome.targetDay);
    sleepAfterSchedulingRetry(state);
  }

  calendar_core::clearRetry(state);
  calendar_core::recordDailyRefreshAttempt(
      state, localClockSnapshot(now), app_config::kDailyRefreshHour);
  state.invalidClockWakeCountDown =
      app_clock::isSupportedEpoch(now)
          ? 0
          : calendar_core::kMaximumInvalidClockWakes;
  sleepUntilNextWake(state, now);
}

[[noreturn]] void runInteractionMode(
    DayBriefRenderer& renderer, calendar_core::RetainedAppState& state) {
  const time_t now = time(nullptr);
  if (!app_clock::isSupportedEpoch(state.selectedDayStartEpoch) &&
      app_clock::isSupportedEpoch(now)) {
    state.selectedDayStartEpoch = app_clock::localDayStart(now);
  }
  if (!updateInteractionMarker(renderer, InteractionState::Active)) {
    sleepUntilNextWake(state, time(nullptr));
  }

  GoogleCalendarClient client;
  DayBriefCache cache;
  while (true) {
    connectivity::shutdownWiFiAndSntp();
    setCpuFrequencyMhz(app_config::kIdleCpuMhz);
    const WheelWaitResult wheel = waitForWheelActionInLightSleep(
        app_config::kInteractionTimeoutMs);
    if (!wheel.hasAction()) {
      Serial.printf("Wheel wait ended: %s\n",
                    wheelWaitStatusName(wheel.status));
      // This removes the active marker with a newly measured battery value.
      // If waiting crossed a 00/30 boundary, this partial update also fulfills
      // that boundary's battery refresh; the next wake can be scheduled ahead.
      updateInteractionMarker(renderer, InteractionState::Idle);
      const time_t wakeTime = time(nullptr);
      if (isDailyRefreshDue(state, wakeTime)) {
        runAutomaticRefresh(renderer, state,
                            AutomaticRefreshReason::Daily, false);
      }
      sleepUntilNextWake(state, wakeTime);
    }

    const int dayOffset = wheel.action == WheelAction::Up     ? 1
                          : wheel.action == WheelAction::Down ? -1
                                                              : 0;
    const time_t previousDay =
        static_cast<time_t>(state.selectedDayStartEpoch);
    time_t loadingDay = previousDay;
    if (app_clock::isSupportedEpoch(loadingDay) && dayOffset != 0) {
      loadingDay = app_clock::shiftLocalDayStart(loadingDay, dayOffset);
    }
    tm loadingDate{};
    const tm* loadingDatePointer = nullptr;
    if (app_clock::isSupportedEpoch(loadingDay)) {
      localtime_r(&loadingDay, &loadingDate);
      loadingDatePointer = &loadingDate;
    }
    const bool loadingDisplayed =
        renderer.updateLoadingStatus(loadingDatePointer);
    const RefreshOutcome outcome = runBriefingRefresh(
        renderer, client, cache, state,
        {wheel.action == WheelAction::Click ? RefreshReason::ManualClean
                                            : RefreshReason::Manual,
         InteractionState::Active, dayOffset});
    if (loadingDisplayed && !outcome.displayUpdated) {
      const HeaderStatus previousHeader = buildHeaderModel(
          previousDay, InteractionState::Active,
          static_cast<time_t>(state.lastDisplayedCalendarEpoch));
      if (!renderer.updateHeaderStatus(previousHeader)) {
        Serial.println("Failed to restore header after DayBrief error.");
      }
    }
    // A manual fetch may span the daily deadline, so re-check immediately.
    const time_t completedAt = time(nullptr);
    if (isDailyRefreshDue(state, completedAt)) {
      runAutomaticRefresh(renderer, state,
                          AutomaticRefreshReason::Daily, false);
    }
  }
}

}  // namespace daybrief_app
