#pragma once

#include <Arduino.h>

namespace connectivity {

bool connectWiFi(String& error);
bool synchronizeClock(time_t& lastSync, String& error);
void shutdownWiFiAndSntp();

}  // namespace connectivity
