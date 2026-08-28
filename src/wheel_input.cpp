#include "wheel_input.h"

#include <Arduino.h>
#include <M5Unified.h>
#include <driver/gpio.h>
#include <driver/rtc_io.h>
#include <esp_timer.h>
#include <soc/gpio_struct.h>

#include "app_config.h"

#if !defined(CONFIG_IDF_TARGET_ESP32)
#error "The wheel interrupt latch implementation requires the original ESP32."
#endif

namespace {

constexpr gpio_num_t kUpPin = GPIO_NUM_37;
constexpr gpio_num_t kClickPin = GPIO_NUM_38;
constexpr gpio_num_t kDownPin = GPIO_NUM_39;
constexpr uint32_t kUpStatusMask = 1U << (kUpPin - GPIO_NUM_32);
constexpr uint32_t kClickStatusMask = 1U << (kClickPin - GPIO_NUM_32);
constexpr uint32_t kDownStatusMask = 1U << (kDownPin - GPIO_NUM_32);
constexpr uint32_t kWheelStatusMask =
    kUpStatusMask | kClickStatusMask | kDownStatusMask;

bool waitForRelease() {
  const uint32_t deadline = millis() + app_config::kButtonReleaseTimeoutMs;
  while (digitalRead(kUpPin) == LOW || digitalRead(kClickPin) == LOW ||
         digitalRead(kDownPin) == LOW) {
    if (static_cast<int32_t>(deadline - millis()) <= 0) return false;
    delay(10);
  }
  return true;
}

bool waitForClickRelease() {
  const uint32_t deadline = millis() + app_config::kButtonReleaseTimeoutMs;
  while (digitalRead(kClickPin) == LOW) {
    if (static_cast<int32_t>(deadline - millis()) <= 0) return false;
    delay(10);
  }
  return true;
}

WheelAction pressedAction() {
  // A center press can momentarily touch a direction contact on the rocker.
  // Prefer Click so a combined signal never changes the selected date.
  if (digitalRead(kClickPin) == LOW) return WheelAction::Click;
  if (digitalRead(kUpPin) == LOW) return WheelAction::Up;
  if (digitalRead(kDownPin) == LOW) return WheelAction::Down;
  return WheelAction::None;
}

WheelAction latchedAction(uint32_t status) {
  if ((status & kClickStatusMask) != 0) return WheelAction::Click;
  if ((status & kUpStatusMask) != 0) return WheelAction::Up;
  if ((status & kDownStatusMask) != 0) return WheelAction::Down;
  return WheelAction::None;
}

// GPIO32-39 map to status1 bits 0-7. The write-one-to-clear register lets us
// preserve a short button press even if the pin is released before wakeup code
// reads its current level.
void clearWheelInterruptLatch(uint32_t mask) {
  GPIO.status1_w1tc.val = mask;
}

uint32_t readWheelInterruptLatch() {
  return GPIO.status1.val & kWheelStatusMask;
}

void resumeDisplay() {
  M5.Display.powerSaveOff();
  delay(10);
}

}  // namespace

bool enableCenterButtonDeepSleepWake() {
  pinMode(kClickPin, INPUT);
  if (!waitForClickRelease()) return false;
  if (rtc_gpio_init(kClickPin) != ESP_OK ||
      rtc_gpio_set_direction(kClickPin, RTC_GPIO_MODE_INPUT_ONLY) != ESP_OK ||
      rtc_gpio_pullup_dis(kClickPin) != ESP_OK ||
      rtc_gpio_pulldown_dis(kClickPin) != ESP_OK) {
    return false;
  }
  return esp_sleep_enable_ext1_wakeup(1ULL << kClickPin,
                                       ESP_EXT1_WAKEUP_ALL_LOW) == ESP_OK;
}

WheelWaitResult waitForWheelActionInLightSleep(uint32_t idleTimeoutMs) {
  if (rtc_gpio_deinit(kUpPin) != ESP_OK ||
      rtc_gpio_deinit(kClickPin) != ESP_OK ||
      rtc_gpio_deinit(kDownPin) != ESP_OK) {
    return {WheelWaitStatus::SetupError, WheelAction::None};
  }
  pinMode(kUpPin, INPUT);
  pinMode(kClickPin, INPUT);
  pinMode(kDownPin, INPUT);
  if (!waitForRelease()) {
    return {WheelWaitStatus::StuckButton, WheelAction::None};
  }
  const int64_t deadline =
      esp_timer_get_time() + static_cast<int64_t>(idleTimeoutMs) * 1000LL;
  M5.Display.waitDisplay();
  M5.Display.powerSaveOn();

  while (esp_timer_get_time() < deadline) {
    const WheelAction beforeSleep = pressedAction();
    if (beforeSleep != WheelAction::None) {
      if (!waitForRelease()) {
        resumeDisplay();
        return {WheelWaitStatus::StuckButton, WheelAction::None};
      }
      resumeDisplay();
      return {WheelWaitStatus::Action, beforeSleep};
    }

    const int64_t remainingUs = deadline - esp_timer_get_time();
    if (remainingUs <= 0) break;

    clearWheelInterruptLatch(kWheelStatusMask);
    if (gpio_wakeup_enable(kUpPin, GPIO_INTR_LOW_LEVEL) != ESP_OK ||
        gpio_wakeup_enable(kClickPin, GPIO_INTR_LOW_LEVEL) != ESP_OK ||
        gpio_wakeup_enable(kDownPin, GPIO_INTR_LOW_LEVEL) != ESP_OK ||
        esp_sleep_enable_gpio_wakeup() != ESP_OK ||
        esp_sleep_enable_timer_wakeup(static_cast<uint64_t>(remainingUs)) !=
            ESP_OK) {
      gpio_wakeup_disable(kUpPin);
      gpio_wakeup_disable(kClickPin);
      gpio_wakeup_disable(kDownPin);
      esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_GPIO);
      esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_TIMER);
      resumeDisplay();
      return {WheelWaitStatus::SetupError, WheelAction::None};
    }
    const esp_err_t sleepResult = esp_light_sleep_start();
    const esp_sleep_wakeup_cause_t wakeCause = esp_sleep_get_wakeup_cause();

    const uint32_t wakeStatus = readWheelInterruptLatch();
    clearWheelInterruptLatch(wakeStatus);
    gpio_wakeup_disable(kUpPin);
    gpio_wakeup_disable(kClickPin);
    gpio_wakeup_disable(kDownPin);
    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_GPIO);
    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_TIMER);

    if (sleepResult != ESP_OK && sleepResult != ESP_ERR_SLEEP_REJECT) {
      resumeDisplay();
      return {WheelWaitStatus::SetupError, WheelAction::None};
    }

    WheelAction action = WheelAction::None;
    if ((sleepResult == ESP_OK && wakeCause == ESP_SLEEP_WAKEUP_GPIO) ||
        sleepResult == ESP_ERR_SLEEP_REJECT) {
      action = latchedAction(wakeStatus);
    }
    if (action == WheelAction::None) action = pressedAction();
    if (action != WheelAction::None) {
      if (!waitForRelease()) {
        resumeDisplay();
        return {WheelWaitStatus::StuckButton, WheelAction::None};
      }
      resumeDisplay();
      return {WheelWaitStatus::Action, action};
    }
  }

  resumeDisplay();
  return {WheelWaitStatus::Timeout, WheelAction::None};
}
