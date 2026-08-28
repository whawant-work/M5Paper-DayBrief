#include "device_power.h"

#include <Arduino.h>
#include <M5Unified.h>
#include <driver/gpio.h>
#include <esp_sleep.h>

#include "connectivity.h"
#include "wheel_input.h"

namespace device_power {
namespace {

constexpr uint64_t kDeepSleepRecoveryMicroseconds =
    30ULL * 60ULL * 1000000ULL;
constexpr uint64_t kNoButtonWakeFallbackMicroseconds =
    30ULL * 60ULL * 1000000ULL;

}  // namespace

void disableUnusedPeripherals() {
  M5.Power.setExtOutput(false);
  auto* touch = M5.Display.touch();
  if (touch != nullptr) touch->sleep();
}

void setDisplayStandby(bool standby) {
  if (standby) {
    M5.Display.waitDisplay();
    M5.Display.powerSaveOn();
  } else {
    M5.Display.powerSaveOff();
    delay(10);
  }
}

[[noreturn]] void enterDeepSleep(uint64_t sleepMicroseconds) {
  connectivity::shutdownWiFiAndSntp();
  disableUnusedPeripherals();
  const bool centerButtonWakeEnabled = enableCenterButtonDeepSleepWake();
  if (sleepMicroseconds == M5.Power.sleep_no_timer &&
      !centerButtonWakeEnabled) {
    sleepMicroseconds = kNoButtonWakeFallbackMicroseconds;
  }

  Serial.printf(
      "Deep sleep: %llu seconds, center wake=%s\n",
      sleepMicroseconds == M5.Power.sleep_no_timer
          ? 0
          : sleepMicroseconds / 1000000ULL,
      centerButtonWakeEnabled ? "enabled" : "disabled");
  Serial.flush();

  // Keep the M5Paper battery power MOSFET enabled during deep sleep.
  gpio_hold_en(GPIO_NUM_2);
  gpio_deep_sleep_hold_en();
  M5.Power.deepSleep(sleepMicroseconds, false);

  // Repeated one-minute recovery boots waste power when the helper fails.
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
  esp_sleep_enable_timer_wakeup(kDeepSleepRecoveryMicroseconds);
  esp_deep_sleep_start();
  abort();
}

}  // namespace device_power
