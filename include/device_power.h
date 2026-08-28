#pragma once

#include <cstdint>

namespace device_power {

void disableUnusedPeripherals();
void setDisplayStandby(bool standby);
[[noreturn]] void enterDeepSleep(uint64_t sleepMicroseconds);

}  // namespace device_power
