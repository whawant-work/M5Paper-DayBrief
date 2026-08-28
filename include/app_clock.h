#pragma once

#include <Arduino.h>

namespace app_clock {

void initializeTimeZone();
bool isSupportedEpoch(time_t value);
time_t localDayStart(time_t value);
time_t shiftLocalDayStart(time_t dayStart, int offset);
void localDayBounds(time_t value, time_t& dayStart, time_t& dayEnd);
int32_t dayKey(time_t value);
String formatLocalTime(time_t value);
bool isRecentSync(time_t now, time_t lastSync);
time_t nextHalfHour(time_t now);

}  // namespace app_clock
