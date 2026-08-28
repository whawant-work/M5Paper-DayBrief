#pragma once

#include <Arduino.h>

#include <ctime>

enum class InteractionState { Idle, Active };
enum class FullRefreshMode { Quality, Clean };
enum class PartialRefreshMode { Fast, Quality };

struct BatteryStatus {
  int level;
  int voltageMv;
  String updatedAt;
  InteractionState interactionState;
};

struct HeaderStatus {
  tm localDate;
  bool dateIsValid;
  String scheduleUpdatedAt;
  BatteryStatus battery;
};
