#include "app_state.h"

namespace calendar_core {
namespace {

constexpr int64_t kSecondsPerDay = 24 * 60 * 60;

void hashByte(uint32_t& hash, uint8_t value) {
  hash ^= value;
  hash *= 16777619u;
}

void hashUint16(uint32_t& hash, uint16_t value) {
  for (unsigned shift = 0; shift < 16; shift += 8) {
    hashByte(hash, static_cast<uint8_t>(value >> shift));
  }
}

void hashUint32(uint32_t& hash, uint32_t value) {
  for (unsigned shift = 0; shift < 32; shift += 8) {
    hashByte(hash, static_cast<uint8_t>(value >> shift));
  }
}

void hashUint64(uint32_t& hash, uint64_t value) {
  for (unsigned shift = 0; shift < 64; shift += 8) {
    hashByte(hash, static_cast<uint8_t>(value >> shift));
  }
}

uint32_t calculateChecksum(const RetainedAppState& state) {
  uint32_t hash = 2166136261u;
  hashUint32(hash, state.magic);
  hashUint16(hash, state.version);
  hashUint32(hash, 0);  // checksum is treated as zero while sealing.
  hashByte(hash, static_cast<uint8_t>(state.plannedTimerWake));
  hashByte(hash, static_cast<uint8_t>(state.retryOperation));
  hashByte(hash, state.retryAttemptCount);
  hashByte(hash, state.invalidClockWakeCountDown);
  hashByte(hash, state.rtcLowRecoveryLatched);
  hashUint64(hash, static_cast<uint64_t>(state.lastNtpSyncEpoch));
  hashUint64(hash, static_cast<uint64_t>(state.selectedDayStartEpoch));
  hashUint64(hash, static_cast<uint64_t>(state.retryDueEpoch));
  hashUint64(hash,
             static_cast<uint64_t>(state.briefingTargetDayStartEpoch));
  hashUint64(hash, static_cast<uint64_t>(state.lastDisplayedCalendarEpoch));
  hashUint32(hash, static_cast<uint32_t>(state.lastDailyAttemptDateKey));
  return hash;
}

bool isSupportedEpoch(int64_t epoch) {
  return epoch >= kMinimumSupportedEpoch &&
         epoch <= kMaximumSupportedEpoch;
}

bool isOptionalSupportedEpoch(int64_t epoch) {
  return epoch == 0 || isSupportedEpoch(epoch);
}

bool isLeapYear(int year) {
  return year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
}

bool isValidDateKey(int32_t dateKey) {
  if (dateKey == 0) return true;

  const int year = dateKey / 10000;
  const int month = dateKey / 100 % 100;
  const int day = dateKey % 100;
  if (year < 2024 || year > 2037 || month < 1 || month > 12 || day < 1) {
    return false;
  }

  constexpr uint8_t daysInMonth[] = {31, 28, 31, 30, 31, 30,
                                      31, 31, 30, 31, 30, 31};
  const int maximumDay =
      month == 2 && isLeapYear(year) ? 29 : daysInMonth[month - 1];
  return day <= maximumDay;
}

bool isUsableClock(const LocalClockSnapshot& clock) {
  return clock.supported && isSupportedEpoch(clock.nowEpoch) &&
         clock.localHour <= 23 && isValidDateKey(clock.localDateKey) &&
         clock.localDateKey != 0;
}

}  // namespace

RetainedAppState initializeRetainedState() {
  RetainedAppState state{};
  state.magic = kRetainedStateMagic;
  state.version = kRetainedStateVersion;
  state.plannedTimerWake = TimerWakePurpose::Periodic;
  state.retryOperation = RetryOperation::None;
  sealRetainedState(state);
  return state;
}

void sealRetainedState(RetainedAppState& state) {
  state.checksum = 0;
  state.checksum = calculateChecksum(state);
}

bool isRetainedStateValid(const RetainedAppState& state, int64_t nowEpoch) {
  if (state.magic != kRetainedStateMagic ||
      state.version != kRetainedStateVersion ||
      state.checksum != calculateChecksum(state)) {
    return false;
  }
  if (state.plannedTimerWake != TimerWakePurpose::Periodic &&
      state.plannedTimerWake != TimerWakePurpose::Retry) {
    return false;
  }
  if (state.retryOperation != RetryOperation::None &&
      state.retryOperation != RetryOperation::Briefing) {
    return false;
  }
  if (state.retryAttemptCount > kMaximumRetryAttempts ||
      state.invalidClockWakeCountDown > kMaximumInvalidClockWakes ||
      state.rtcLowRecoveryLatched > 1) {
    return false;
  }
  if (!isOptionalSupportedEpoch(state.lastNtpSyncEpoch) ||
      !isOptionalSupportedEpoch(state.selectedDayStartEpoch) ||
      !isOptionalSupportedEpoch(state.retryDueEpoch) ||
      !isOptionalSupportedEpoch(state.briefingTargetDayStartEpoch) ||
      !isOptionalSupportedEpoch(state.lastDisplayedCalendarEpoch) ||
      !isValidDateKey(state.lastDailyAttemptDateKey)) {
    return false;
  }
  const bool hasRetry = state.retryAttemptCount != 0;
  if ((state.retryOperation == RetryOperation::None) != !hasRetry ||
      (state.retryDueEpoch != 0 && !hasRetry)) {
    return false;
  }
  if (state.retryOperation == RetryOperation::None &&
      state.briefingTargetDayStartEpoch != 0) {
    return false;
  }
  if (state.retryDueEpoch != 0) {
    if (isSupportedEpoch(nowEpoch) &&
        (state.retryDueEpoch < nowEpoch - kSecondsPerDay ||
         state.retryDueEpoch > nowEpoch + kSecondsPerDay)) {
      return false;
    }
  }
  return true;
}

bool isDailyRefreshDue(const RetainedAppState& state,
                       const LocalClockSnapshot& clock, uint8_t dailyHour) {
  if (dailyHour > 23) return false;
  if (!clock.supported) return state.invalidClockWakeCountDown == 0;
  if (!isUsableClock(clock)) return false;
  return clock.localHour >= dailyHour &&
         state.lastDailyAttemptDateKey != clock.localDateKey;
}

void recordDailyRefreshAttempt(RetainedAppState& state,
                               const LocalClockSnapshot& clock,
                               uint8_t dailyHour) {
  if (dailyHour <= 23 && isUsableClock(clock) &&
      clock.localHour >= dailyHour) {
    state.lastDailyAttemptDateKey = clock.localDateKey;
  }
}

void clearRetry(RetainedAppState& state) {
  state.retryOperation = RetryOperation::None;
  state.retryAttemptCount = 0;
  state.retryDueEpoch = 0;
  state.briefingTargetDayStartEpoch = 0;
  state.plannedTimerWake = TimerWakePurpose::Periodic;
}

bool scheduleRetry(RetainedAppState& state, int64_t nowEpoch,
                   int64_t delaySeconds) {
  if (state.retryAttemptCount >= kMaximumRetryAttempts ||
      state.retryOperation == RetryOperation::None ||
      !isSupportedEpoch(nowEpoch) || delaySeconds <= 0 ||
      delaySeconds > kSecondsPerDay ||
      nowEpoch > kMaximumSupportedEpoch - delaySeconds) {
    return false;
  }

  ++state.retryAttemptCount;
  state.retryDueEpoch = nowEpoch + delaySeconds;
  state.plannedTimerWake = TimerWakePurpose::Retry;
  return true;
}

bool scheduleRelativeRetry(RetainedAppState& state) {
  if (state.retryAttemptCount >= kMaximumRetryAttempts ||
      state.retryOperation == RetryOperation::None) {
    return false;
  }
  ++state.retryAttemptCount;
  state.retryDueEpoch = 0;
  state.plannedTimerWake = TimerWakePurpose::Retry;
  return true;
}

}  // namespace calendar_core
