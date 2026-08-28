#include <unity.h>

#include <cstring>

#include "app_state.h"

using calendar_core::LocalClockSnapshot;
using calendar_core::RetainedAppState;
using calendar_core::RetryOperation;
using calendar_core::TimerWakePurpose;

namespace {

constexpr int64_t kNow = 1735776000;  // 2025-01-02 00:00:00 UTC

RetainedAppState populatedState() {
  RetainedAppState state = calendar_core::initializeRetainedState();
  state.plannedTimerWake = TimerWakePurpose::Retry;
  state.retryOperation = RetryOperation::Briefing;
  state.retryAttemptCount = 1;
  state.invalidClockWakeCountDown = 2;
  state.rtcLowRecoveryLatched = 1;
  state.lastNtpSyncEpoch = kNow - 60;
  state.selectedDayStartEpoch = kNow;
  state.retryDueEpoch = kNow + 900;
  state.briefingTargetDayStartEpoch = kNow;
  state.lastDisplayedCalendarEpoch = kNow - 120;
  state.lastDailyAttemptDateKey = 20250102;
  calendar_core::sealRetainedState(state);
  return state;
}

void prepareBriefingRetry(RetainedAppState& state) {
  state.retryOperation = RetryOperation::Briefing;
  state.briefingTargetDayStartEpoch = kNow;
}

void assertRejectedAfterSeal(RetainedAppState state, int64_t now = kNow) {
  calendar_core::sealRetainedState(state);
  TEST_ASSERT_FALSE(calendar_core::isRetainedStateValid(state, now));
}

void assertChecksumRejects(const RetainedAppState& state) {
  TEST_ASSERT_FALSE(calendar_core::isRetainedStateValid(state, kNow));
}

}  // namespace

void test_initialized_state_roundtrip() {
  const RetainedAppState state = calendar_core::initializeRetainedState();
  TEST_ASSERT_EQUAL_HEX32(calendar_core::kRetainedStateMagic, state.magic);
  TEST_ASSERT_EQUAL_UINT16(calendar_core::kRetainedStateVersion,
                           state.version);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(TimerWakePurpose::Periodic),
                        static_cast<int>(state.plannedTimerWake));
  TEST_ASSERT_TRUE(calendar_core::isRetainedStateValid(state, kNow));
}

void test_seal_restores_roundtrip_after_mutation() {
  RetainedAppState state = calendar_core::initializeRetainedState();
  state.lastNtpSyncEpoch = kNow;
  TEST_ASSERT_FALSE(calendar_core::isRetainedStateValid(state, kNow));
  calendar_core::sealRetainedState(state);
  TEST_ASSERT_TRUE(calendar_core::isRetainedStateValid(state, kNow));
}

void test_checksum_includes_metadata_fields() {
  const RetainedAppState original = populatedState();
  RetainedAppState changed = original;
  ++changed.magic;
  assertChecksumRejects(changed);
  changed = original;
  ++changed.version;
  assertChecksumRejects(changed);
  changed = original;
  changed.checksum ^= 1;
  assertChecksumRejects(changed);
}

void test_checksum_includes_control_fields() {
  const RetainedAppState original = populatedState();
  RetainedAppState changed = original;
  changed.plannedTimerWake = TimerWakePurpose::Periodic;
  assertChecksumRejects(changed);
  changed = original;
  changed.retryOperation = RetryOperation::None;
  assertChecksumRejects(changed);
  changed = original;
  ++changed.retryAttemptCount;
  assertChecksumRejects(changed);
  changed = original;
  ++changed.invalidClockWakeCountDown;
  assertChecksumRejects(changed);
  changed = original;
  changed.rtcLowRecoveryLatched = 0;
  assertChecksumRejects(changed);
}

void test_checksum_includes_every_epoch_field() {
  const RetainedAppState original = populatedState();
  RetainedAppState changed = original;
  ++changed.lastNtpSyncEpoch;
  assertChecksumRejects(changed);
  changed = original;
  ++changed.selectedDayStartEpoch;
  assertChecksumRejects(changed);
  changed = original;
  ++changed.retryDueEpoch;
  assertChecksumRejects(changed);
  changed = original;
  ++changed.briefingTargetDayStartEpoch;
  assertChecksumRejects(changed);
  changed = original;
  ++changed.lastDisplayedCalendarEpoch;
  assertChecksumRejects(changed);
}

void test_checksum_includes_daily_date_key() {
  RetainedAppState state = populatedState();
  state.lastDailyAttemptDateKey = 20250103;
  assertChecksumRejects(state);
}

void test_checksum_ignores_raw_padding() {
  RetainedAppState first;
  RetainedAppState second;
  std::memset(&first, 0x55, sizeof(first));
  std::memset(&second, 0xAA, sizeof(second));

  const RetainedAppState values = populatedState();
  first.magic = second.magic = values.magic;
  first.version = second.version = values.version;
  first.plannedTimerWake = second.plannedTimerWake = values.plannedTimerWake;
  first.retryOperation = second.retryOperation = values.retryOperation;
  first.retryAttemptCount = second.retryAttemptCount = values.retryAttemptCount;
  first.invalidClockWakeCountDown = second.invalidClockWakeCountDown =
      values.invalidClockWakeCountDown;
  first.rtcLowRecoveryLatched = second.rtcLowRecoveryLatched =
      values.rtcLowRecoveryLatched;
  first.lastNtpSyncEpoch = second.lastNtpSyncEpoch = values.lastNtpSyncEpoch;
  first.selectedDayStartEpoch = second.selectedDayStartEpoch =
      values.selectedDayStartEpoch;
  first.retryDueEpoch = second.retryDueEpoch = values.retryDueEpoch;
  first.briefingTargetDayStartEpoch =
      second.briefingTargetDayStartEpoch =
          values.briefingTargetDayStartEpoch;
  first.lastDisplayedCalendarEpoch = second.lastDisplayedCalendarEpoch =
      values.lastDisplayedCalendarEpoch;
  first.lastDailyAttemptDateKey = second.lastDailyAttemptDateKey =
      values.lastDailyAttemptDateKey;

  calendar_core::sealRetainedState(first);
  calendar_core::sealRetainedState(second);
  TEST_ASSERT_EQUAL_HEX32(first.checksum, second.checksum);
}

void test_invalid_magic_and_version_are_rejected() {
  RetainedAppState state = populatedState();
  state.magic = 0;
  assertRejectedAfterSeal(state);
  state = populatedState();
  state.version = 1;
  assertRejectedAfterSeal(state);
}

void test_invalid_wake_enum_is_rejected() {
  RetainedAppState state = populatedState();
  state.plannedTimerWake = static_cast<TimerWakePurpose>(2);
  assertRejectedAfterSeal(state);
}

void test_invalid_retry_operation_is_rejected() {
  RetainedAppState state = populatedState();
  state.retryOperation = static_cast<RetryOperation>(2);
  assertRejectedAfterSeal(state);
}

void test_count_and_latch_ranges_are_rejected() {
  RetainedAppState state = populatedState();
  state.retryAttemptCount = calendar_core::kMaximumRetryAttempts + 1;
  assertRejectedAfterSeal(state);
  state = populatedState();
  state.invalidClockWakeCountDown =
      calendar_core::kMaximumInvalidClockWakes + 1;
  assertRejectedAfterSeal(state);
  state = populatedState();
  state.rtcLowRecoveryLatched = 2;
  assertRejectedAfterSeal(state);
}

void test_each_epoch_field_requires_supported_or_zero() {
  RetainedAppState state = populatedState();
  state.lastNtpSyncEpoch = calendar_core::kMinimumSupportedEpoch - 1;
  assertRejectedAfterSeal(state);
  state = populatedState();
  state.selectedDayStartEpoch = calendar_core::kMaximumSupportedEpoch + 1;
  assertRejectedAfterSeal(state);
  state = populatedState();
  state.retryDueEpoch = calendar_core::kMinimumSupportedEpoch - 1;
  assertRejectedAfterSeal(state);
  state = populatedState();
  state.briefingTargetDayStartEpoch =
      calendar_core::kMaximumSupportedEpoch + 1;
  assertRejectedAfterSeal(state);
  state = populatedState();
  state.lastDisplayedCalendarEpoch = calendar_core::kMaximumSupportedEpoch + 1;
  assertRejectedAfterSeal(state);
}

void test_retry_due_must_be_within_twenty_four_hours() {
  RetainedAppState state = populatedState();
  state.retryDueEpoch = kNow - 24 * 60 * 60;
  calendar_core::sealRetainedState(state);
  TEST_ASSERT_TRUE(calendar_core::isRetainedStateValid(state, kNow));
  state.retryDueEpoch = kNow + 24 * 60 * 60;
  calendar_core::sealRetainedState(state);
  TEST_ASSERT_TRUE(calendar_core::isRetainedStateValid(state, kNow));
  state.retryDueEpoch = kNow - 24 * 60 * 60 - 1;
  assertRejectedAfterSeal(state);
  state.retryDueEpoch = kNow + 24 * 60 * 60 + 1;
  assertRejectedAfterSeal(state);
}

void test_retry_due_survives_an_invalid_current_clock() {
  RetainedAppState state = populatedState();
  TEST_ASSERT_TRUE(calendar_core::isRetainedStateValid(state, 0));
}

void test_date_key_checks_gregorian_calendar() {
  RetainedAppState state = populatedState();
  state.lastDailyAttemptDateKey = 20240229;
  calendar_core::sealRetainedState(state);
  TEST_ASSERT_TRUE(calendar_core::isRetainedStateValid(state, kNow));

  const int32_t invalidKeys[] = {20230228, 20240001, 20241301,
                                 20240431, 20250229, 20380101};
  for (int32_t key : invalidKeys) {
    state = populatedState();
    state.lastDailyAttemptDateKey = key;
    assertRejectedAfterSeal(state);
  }
}

void test_daily_refresh_is_not_due_before_hour() {
  const RetainedAppState state = calendar_core::initializeRetainedState();
  const LocalClockSnapshot clock{kNow, true, 5, 20250102};
  TEST_ASSERT_FALSE(calendar_core::isDailyRefreshDue(state, clock, 6));
}

void test_daily_refresh_is_due_at_exact_hour() {
  const RetainedAppState state = calendar_core::initializeRetainedState();
  const LocalClockSnapshot clock{kNow, true, 6, 20250102};
  TEST_ASSERT_TRUE(calendar_core::isDailyRefreshDue(state, clock, 6));
}

void test_daily_refresh_rejects_duplicate_date() {
  RetainedAppState state = calendar_core::initializeRetainedState();
  state.lastDailyAttemptDateKey = 20250102;
  const LocalClockSnapshot clock{kNow, true, 12, 20250102};
  TEST_ASSERT_FALSE(calendar_core::isDailyRefreshDue(state, clock, 6));
}

void test_daily_refresh_is_due_with_pending_retry() {
  RetainedAppState state = calendar_core::initializeRetainedState();
  prepareBriefingRetry(state);
  TEST_ASSERT_TRUE(calendar_core::scheduleRetry(state, kNow, 900));
  const LocalClockSnapshot clock{kNow, true, 12, 20250102};
  TEST_ASSERT_TRUE(calendar_core::isDailyRefreshDue(state, clock, 6));

  state = calendar_core::initializeRetainedState();
  prepareBriefingRetry(state);
  TEST_ASSERT_TRUE(calendar_core::scheduleRelativeRetry(state));
  TEST_ASSERT_TRUE(calendar_core::isDailyRefreshDue(state, clock, 6));
}

void test_invalid_clock_uses_wake_countdown() {
  RetainedAppState state = calendar_core::initializeRetainedState();
  const LocalClockSnapshot invalidClock{0, false, 0, 0};
  state.invalidClockWakeCountDown = 1;
  TEST_ASSERT_FALSE(
      calendar_core::isDailyRefreshDue(state, invalidClock, 6));
  state.invalidClockWakeCountDown = 0;
  TEST_ASSERT_TRUE(calendar_core::isDailyRefreshDue(state, invalidClock, 6));
  state.retryDueEpoch = kNow;
  TEST_ASSERT_TRUE(
      calendar_core::isDailyRefreshDue(state, invalidClock, 6));
}

void test_daily_refresh_rejects_invalid_clock_components() {
  const RetainedAppState state = calendar_core::initializeRetainedState();
  TEST_ASSERT_FALSE(calendar_core::isDailyRefreshDue(
      state, {kNow, true, 24, 20250102}, 6));
  TEST_ASSERT_FALSE(calendar_core::isDailyRefreshDue(
      state, {kNow, true, 6, 20250229}, 6));
  TEST_ASSERT_FALSE(calendar_core::isDailyRefreshDue(
      state, {0, true, 6, 20250102}, 6));
  TEST_ASSERT_FALSE(calendar_core::isDailyRefreshDue(
      state, {kNow, true, 6, 20250102}, 24));
}

void test_record_attempt_only_records_due_valid_date() {
  RetainedAppState state = calendar_core::initializeRetainedState();
  calendar_core::recordDailyRefreshAttempt(
      state, {kNow, true, 5, 20250102}, 6);
  TEST_ASSERT_EQUAL_INT32(0, state.lastDailyAttemptDateKey);
  calendar_core::recordDailyRefreshAttempt(
      state, {kNow, true, 6, 20250102}, 6);
  TEST_ASSERT_EQUAL_INT32(20250102, state.lastDailyAttemptDateKey);
  calendar_core::recordDailyRefreshAttempt(state, {0, false, 0, 0}, 6);
  TEST_ASSERT_EQUAL_INT32(20250102, state.lastDailyAttemptDateKey);
}

void test_schedule_retry_updates_intuitive_state() {
  RetainedAppState state = calendar_core::initializeRetainedState();
  prepareBriefingRetry(state);
  TEST_ASSERT_TRUE(calendar_core::scheduleRetry(state, kNow, 15 * 60));
  TEST_ASSERT_EQUAL_UINT8(1, state.retryAttemptCount);
  TEST_ASSERT_EQUAL_INT64(kNow + 15 * 60, state.retryDueEpoch);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(TimerWakePurpose::Retry),
                        static_cast<int>(state.plannedTimerWake));
  TEST_ASSERT_TRUE(calendar_core::scheduleRetry(state, kNow, 30 * 60));
  TEST_ASSERT_EQUAL_UINT8(2, state.retryAttemptCount);
  TEST_ASSERT_EQUAL_INT64(kNow + 30 * 60, state.retryDueEpoch);
}

void test_schedule_retry_stops_at_maximum() {
  RetainedAppState state = calendar_core::initializeRetainedState();
  prepareBriefingRetry(state);
  TEST_ASSERT_TRUE(calendar_core::scheduleRetry(state, kNow, 1));
  TEST_ASSERT_TRUE(calendar_core::scheduleRetry(state, kNow, 2));
  TEST_ASSERT_TRUE(calendar_core::scheduleRetry(state, kNow, 3));
  TEST_ASSERT_FALSE(calendar_core::scheduleRetry(state, kNow, 4));
  TEST_ASSERT_EQUAL_UINT8(calendar_core::kMaximumRetryAttempts,
                          state.retryAttemptCount);
  TEST_ASSERT_EQUAL_INT64(kNow + 3, state.retryDueEpoch);
}

void test_schedule_retry_rejects_invalid_time_and_delay() {
  RetainedAppState state = calendar_core::initializeRetainedState();
  prepareBriefingRetry(state);
  TEST_ASSERT_FALSE(calendar_core::scheduleRetry(state, 0, 60));
  TEST_ASSERT_FALSE(calendar_core::scheduleRetry(state, kNow, 0));
  TEST_ASSERT_FALSE(calendar_core::scheduleRetry(state, kNow, -1));
  TEST_ASSERT_FALSE(
      calendar_core::scheduleRetry(state, kNow, 24 * 60 * 60 + 1));
  TEST_ASSERT_FALSE(calendar_core::scheduleRetry(
      state, calendar_core::kMaximumSupportedEpoch, 1));
  TEST_ASSERT_EQUAL_UINT8(0, state.retryAttemptCount);
}

void test_relative_retry_does_not_require_a_clock() {
  RetainedAppState state = calendar_core::initializeRetainedState();
  prepareBriefingRetry(state);
  for (uint8_t attempt = 1; attempt <= calendar_core::kMaximumRetryAttempts;
       ++attempt) {
    TEST_ASSERT_TRUE(calendar_core::scheduleRelativeRetry(state));
    TEST_ASSERT_EQUAL_UINT8(attempt, state.retryAttemptCount);
    TEST_ASSERT_EQUAL_INT64(0, state.retryDueEpoch);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(TimerWakePurpose::Retry),
                          static_cast<int>(state.plannedTimerWake));
  }
  TEST_ASSERT_FALSE(calendar_core::scheduleRelativeRetry(state));
}

void test_clear_retry_resets_retry_state() {
  RetainedAppState state = calendar_core::initializeRetainedState();
  prepareBriefingRetry(state);
  TEST_ASSERT_TRUE(calendar_core::scheduleRetry(state, kNow, 900));
  calendar_core::clearRetry(state);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(RetryOperation::None),
                        static_cast<int>(state.retryOperation));
  TEST_ASSERT_EQUAL_UINT8(0, state.retryAttemptCount);
  TEST_ASSERT_EQUAL_INT64(0, state.retryDueEpoch);
  TEST_ASSERT_EQUAL_INT64(0, state.briefingTargetDayStartEpoch);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(TimerWakePurpose::Periodic),
                        static_cast<int>(state.plannedTimerWake));
}

void test_retry_requires_operation_and_consistent_count() {
  RetainedAppState state = calendar_core::initializeRetainedState();
  TEST_ASSERT_FALSE(calendar_core::scheduleRetry(state, kNow, 900));

  state.retryAttemptCount = 1;
  assertRejectedAfterSeal(state);

  state = populatedState();
  state.retryOperation = RetryOperation::None;
  assertRejectedAfterSeal(state);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_initialized_state_roundtrip);
  RUN_TEST(test_seal_restores_roundtrip_after_mutation);
  RUN_TEST(test_checksum_includes_metadata_fields);
  RUN_TEST(test_checksum_includes_control_fields);
  RUN_TEST(test_checksum_includes_every_epoch_field);
  RUN_TEST(test_checksum_includes_daily_date_key);
  RUN_TEST(test_checksum_ignores_raw_padding);
  RUN_TEST(test_invalid_magic_and_version_are_rejected);
  RUN_TEST(test_invalid_wake_enum_is_rejected);
  RUN_TEST(test_invalid_retry_operation_is_rejected);
  RUN_TEST(test_count_and_latch_ranges_are_rejected);
  RUN_TEST(test_each_epoch_field_requires_supported_or_zero);
  RUN_TEST(test_retry_due_must_be_within_twenty_four_hours);
  RUN_TEST(test_retry_due_survives_an_invalid_current_clock);
  RUN_TEST(test_date_key_checks_gregorian_calendar);
  RUN_TEST(test_daily_refresh_is_not_due_before_hour);
  RUN_TEST(test_daily_refresh_is_due_at_exact_hour);
  RUN_TEST(test_daily_refresh_rejects_duplicate_date);
  RUN_TEST(test_daily_refresh_is_due_with_pending_retry);
  RUN_TEST(test_invalid_clock_uses_wake_countdown);
  RUN_TEST(test_daily_refresh_rejects_invalid_clock_components);
  RUN_TEST(test_record_attempt_only_records_due_valid_date);
  RUN_TEST(test_schedule_retry_updates_intuitive_state);
  RUN_TEST(test_schedule_retry_stops_at_maximum);
  RUN_TEST(test_schedule_retry_rejects_invalid_time_and_delay);
  RUN_TEST(test_relative_retry_does_not_require_a_clock);
  RUN_TEST(test_clear_retry_resets_retry_state);
  RUN_TEST(test_retry_requires_operation_and_consistent_count);
  return UNITY_END();
}
