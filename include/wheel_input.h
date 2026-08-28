#pragma once

#include <cstdint>

enum class WheelAction : uint16_t {
  None = 0,
  Up = 1,
  Click = 2,
  Down = 3,
};

enum class WheelWaitStatus : uint8_t {
  Action,
  Timeout,
  StuckButton,
  SetupError,
};

struct WheelWaitResult {
  WheelWaitStatus status;
  WheelAction action;

  bool hasAction() const { return status == WheelWaitStatus::Action; }
};

bool enableCenterButtonDeepSleepWake();
WheelWaitResult waitForWheelActionInLightSleep(uint32_t idleTimeoutMs);
