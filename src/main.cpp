#include <Arduino.h>
#include <M5Unified.h>
#include <esp32-hal-cpu.h>
#include <esp_sleep.h>
#include <esp_system.h>

#include "app_clock.h"
#include "app_config.h"
#include "app_state.h"
#include "daybrief_app.h"
#include "daybrief_renderer.h"
#include "device_power.h"

namespace {

constexpr uint64_t kSafeFallbackSleepMicroseconds =
    30ULL * 60ULL * 1000000ULL;

RTC_NOINIT_ATTR calendar_core::RetainedAppState retainedState;

const char* timerWakeName(calendar_core::TimerWakePurpose purpose) {
  switch (purpose) {
    case calendar_core::TimerWakePurpose::Retry:
      return "retry";
    case calendar_core::TimerWakePurpose::Periodic:
      return "periodic";
  }
  return "unknown";
}

void initializeHardware() {
  auto config = M5.config();
  config.clear_display = false;
  config.output_power = false;
  config.internal_imu = false;
  config.internal_rtc = true;
  config.internal_mic = false;
  config.internal_spk = false;
  config.external_display_value = 0;
  config.external_speaker_value = 0;
  config.fallback_board = m5::board_t::board_M5Paper;
  M5.begin(config);
  app_clock::initializeTimeZone();
  device_power::disableUnusedPeripherals();
}

bool retryCoincidesWithPeriodicWake(int64_t retryEpoch) {
  if (!app_clock::isSupportedEpoch(retryEpoch)) return false;
  const time_t value = static_cast<time_t>(retryEpoch);
  tm local{};
  localtime_r(&value, &local);
  return local.tm_sec == 0 && (local.tm_min == 0 || local.tm_min == 30);
}

[[noreturn]] void sleepForSafeFallback() {
  retainedState.plannedTimerWake =
      calendar_core::TimerWakePurpose::Periodic;
  calendar_core::sealRetainedState(retainedState);
  device_power::enterDeepSleep(kSafeFallbackSleepMicroseconds);
}

}  // namespace

void setup() {
  const esp_sleep_wakeup_cause_t wakeCause = esp_sleep_get_wakeup_cause();
  const esp_reset_reason_t resetReason = esp_reset_reason();

  setCpuFrequencyMhz(app_config::kIdleCpuMhz);
  Serial.begin(app_config::kSerialBaud);
  initializeHardware();

  const time_t now = time(nullptr);
  const bool stateWasRetained =
      resetReason == ESP_RST_DEEPSLEEP &&
      calendar_core::isRetainedStateValid(retainedState, now);
  if (!stateWasRetained) {
    retainedState = calendar_core::initializeRetainedState();
  }
  const calendar_core::TimerWakePurpose plannedTimerWake =
      retainedState.plannedTimerWake;
  const bool plannedRetryIncludedPeriodicBattery =
      retryCoincidesWithPeriodicWake(retainedState.retryDueEpoch);

  Serial.printf(
      "Wake: reset=%d cause=%d retained=%s timer=%s epoch=%lld\n",
      static_cast<int>(resetReason), static_cast<int>(wakeCause),
      stateWasRetained ? "yes" : "no", timerWakeName(plannedTimerWake),
      static_cast<long long>(now));

  if (M5.getBoard() != m5::board_t::board_M5Paper) {
    Serial.printf("Expected M5Paper, detected board %d.\n",
                  static_cast<int>(M5.getBoard()));
    sleepForSafeFallback();
  }

  const bool rtcVoltageLow = M5.Rtc.isEnabled() && M5.Rtc.getVoltLow();
  const bool rtcRecoveryNeeded =
      rtcVoltageLow && retainedState.rtcLowRecoveryLatched == 0;
  if (rtcRecoveryNeeded) {
    retainedState.lastNtpSyncEpoch = 0;
    if (retainedState.retryAttemptCount > 0) {
      // An absolute deadline is unusable after RTC-low, but its attempt count
      // and operation-specific target still preserve the retry's meaning.
      retainedState.retryDueEpoch = 0;
    } else {
      calendar_core::clearRetry(retainedState);
    }
    retainedState.invalidClockWakeCountDown = 0;
    retainedState.lastDailyAttemptDateKey = 0;
    retainedState.rtcLowRecoveryLatched = 1;
  } else if (!rtcVoltageLow) {
    retainedState.rtcLowRecoveryLatched = 0;
  }

  DayBriefRenderer renderer(M5.Display);
  renderer.begin();
  if (!renderer.hasExpectedDisplaySize()) {
    Serial.printf("Unexpected display size: %dx%d\n", M5.Display.width(),
                  M5.Display.height());
    sleepForSafeFallback();
  }

  if (wakeCause == ESP_SLEEP_WAKEUP_EXT1) {
    daybrief_app::runInteractionMode(renderer, retainedState);
  }

  if (!stateWasRetained) {
    daybrief_app::runAutomaticRefresh(
        renderer, retainedState,
        daybrief_app::AutomaticRefreshReason::ColdBoot, false);
  }

  const bool timerWake =
      stateWasRetained && wakeCause == ESP_SLEEP_WAKEUP_TIMER;
  const bool periodicTimerWake =
      timerWake &&
      plannedTimerWake == calendar_core::TimerWakePurpose::Periodic;
  if (periodicTimerWake && !rtcRecoveryNeeded &&
      !app_clock::isSupportedEpoch(now)) {
    if (retainedState.invalidClockWakeCountDown > 0) {
      --retainedState.invalidClockWakeCountDown;
    }
  }

  if (rtcRecoveryNeeded ||
      (timerWake && daybrief_app::isDailyRefreshDue(retainedState, now))) {
    daybrief_app::runAutomaticRefresh(
        renderer, retainedState,
        daybrief_app::AutomaticRefreshReason::Daily, periodicTimerWake);
  }

  if (timerWake &&
      plannedTimerWake == calendar_core::TimerWakePurpose::Retry) {
    daybrief_app::runAutomaticRefresh(
        renderer, retainedState,
        daybrief_app::AutomaticRefreshReason::Retry,
        plannedRetryIncludedPeriodicBattery);
  }

  if (periodicTimerWake) {
    if (!daybrief_app::updatePeriodicBattery(renderer)) {
      Serial.println("Periodic battery display update failed.");
    }
    daybrief_app::sleepUntilNextWake(retainedState, now);
  }

  Serial.println("Unexpected wake source; returning to deep sleep.");
  daybrief_app::sleepUntilNextWake(retainedState, now);
}

void loop() {
  delay(1000);
}
