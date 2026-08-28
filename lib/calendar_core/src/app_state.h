#pragma once

#include <cstdint>

namespace calendar_core {

enum class TimerWakePurpose : uint8_t {
  Periodic,
  Retry,
};

enum class RetryOperation : uint8_t {
  None,
  Briefing,
};

constexpr uint32_t kRetainedStateMagic = 0x44425237;  // "DBR7"
constexpr uint16_t kRetainedStateVersion = 4;
constexpr uint8_t kMaximumRetryAttempts = 3;
constexpr uint8_t kMaximumInvalidClockWakes = 48;
constexpr int64_t kMinimumSupportedEpoch = 1704067200;  // 2024-01-01 UTC
constexpr int64_t kMaximumSupportedEpoch = 2145916799;  // 2037-12-31 UTC

struct RetainedAppState {
  uint32_t magic;
  uint16_t version;
  uint32_t checksum;
  TimerWakePurpose plannedTimerWake;
  RetryOperation retryOperation;
  uint8_t retryAttemptCount;
  uint8_t invalidClockWakeCountDown;
  uint8_t rtcLowRecoveryLatched;
  int64_t lastNtpSyncEpoch;
  int64_t selectedDayStartEpoch;
  int64_t retryDueEpoch;
  int64_t briefingTargetDayStartEpoch;
  int64_t lastDisplayedCalendarEpoch;
  int32_t lastDailyAttemptDateKey;
};

struct LocalClockSnapshot {
  int64_t nowEpoch;
  bool supported;
  uint8_t localHour;
  int32_t localDateKey;
};

RetainedAppState initializeRetainedState();

// Mutating functions intentionally do not update the checksum. After all state
// changes, call sealRetainedState() immediately before entering deep sleep.
void sealRetainedState(RetainedAppState& state);
bool isRetainedStateValid(const RetainedAppState& state, int64_t nowEpoch);

bool isDailyRefreshDue(const RetainedAppState& state,
                       const LocalClockSnapshot& clock, uint8_t dailyHour);
void recordDailyRefreshAttempt(RetainedAppState& state,
                               const LocalClockSnapshot& clock,
                               uint8_t dailyHour);

void clearRetry(RetainedAppState& state);
bool scheduleRetry(RetainedAppState& state, int64_t nowEpoch,
                   int64_t delaySeconds);
bool scheduleRelativeRetry(RetainedAppState& state);

}  // namespace calendar_core
