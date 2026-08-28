#pragma once

#include <ctime>

#include "app_state.h"
#include "daybrief_renderer.h"

namespace daybrief_app {

enum class AutomaticRefreshReason {
  ColdBoot,
  Daily,
  Retry,
};

bool isDailyRefreshDue(const calendar_core::RetainedAppState& state,
                       time_t now);
bool updatePeriodicBattery(DayBriefRenderer& renderer);

[[noreturn]] void sleepUntilNextWake(
    calendar_core::RetainedAppState& state, time_t now);
[[noreturn]] void runAutomaticRefresh(
    DayBriefRenderer& renderer, calendar_core::RetainedAppState& state,
    AutomaticRefreshReason reason, bool periodicBatteryDue);
[[noreturn]] void runInteractionMode(
    DayBriefRenderer& renderer, calendar_core::RetainedAppState& state);

}  // namespace daybrief_app
