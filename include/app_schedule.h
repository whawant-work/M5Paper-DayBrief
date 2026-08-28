#pragma once

#include <cstdint>

namespace app_schedule {

enum class WakeKind : uint8_t {
  Periodic,
  Retry,
};

struct WakePlan {
  int64_t epoch;
  WakeKind kind;
};

constexpr uint16_t kRetryDelayMinutes[] = {15, 30, 60};

constexpr uint8_t maximumRetryCount() {
  return sizeof(kRetryDelayMinutes) / sizeof(kRetryDelayMinutes[0]);
}

constexpr uint16_t retryDelayMinutes(uint8_t completedRetries) {
  return completedRetries < maximumRetryCount()
             ? kRetryDelayMinutes[completedRetries]
             : 0;
}

constexpr int64_t futureEpoch(int64_t now, int64_t candidate) {
  return candidate > now ? candidate : now + 1;
}

constexpr WakePlan nextWake(int64_t now, int64_t periodicWake,
                             int64_t retryDue) {
  // Retry wins a tie so one wake can perform both the due retry and battery
  // measurement instead of scheduling two consecutive wakeups.
  const int64_t periodic = futureEpoch(now, periodicWake);
  return retryDue != 0 && retryDue <= periodic
             ? WakePlan{retryDue > now ? retryDue : now + 1, WakeKind::Retry}
              : WakePlan{periodic, WakeKind::Periodic};
}

static_assert(retryDelayMinutes(0) == 15, "first retry delay");
static_assert(retryDelayMinutes(1) == 30, "second retry delay");
static_assert(retryDelayMinutes(2) == 60, "third retry delay");
static_assert(retryDelayMinutes(3) == 0, "retry limit");
static_assert(maximumRetryCount() == 3, "retry count");
static_assert(nextWake(1000, 2800, 1900).kind == WakeKind::Retry,
              "retry should precede periodic wake");
static_assert(nextWake(1000, 1900, 2800).kind == WakeKind::Periodic,
              "periodic wake should precede retry");
static_assert(nextWake(1000, 900, 0).epoch == 1001,
              "past periodic wake should be corrected");

}  // namespace app_schedule
