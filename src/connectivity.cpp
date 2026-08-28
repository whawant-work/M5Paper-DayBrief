#include "connectivity.h"

#include <M5Unified.h>
#include <WiFi.h>
#include <esp_sntp.h>

#include "app_clock.h"
#include "app_config.h"

namespace connectivity {

bool connectWiFi(String& error) {
  WiFi.mode(WIFI_STA);
  WiFi.persistent(false);
  WiFi.setAutoReconnect(false);
  WiFi.setSleep(false);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  const uint32_t deadline = millis() + app_config::kWiFiConnectTimeoutMs;
  while (WiFi.status() != WL_CONNECTED &&
         static_cast<int32_t>(deadline - millis()) > 0) {
    delay(100);
  }
  if (WiFi.status() != WL_CONNECTED) {
    error = "제한 시간 안에 WiFi에 연결하지 못했습니다.";
    Serial.printf("WiFi connection timeout, status=%d\n", WiFi.status());
    return false;
  }

  Serial.printf("WiFi connected: %s\n", WiFi.localIP().toString().c_str());
  return true;
}

bool synchronizeClock(time_t& lastSync, String& error) {
  configTzTime(app_config::kTimeZone, "time.google.com", "time.cloudflare.com",
               "pool.ntp.org");
  const uint32_t deadline = millis() + app_config::kNtpSyncTimeoutMs;
  bool completed = false;
  while (static_cast<int32_t>(deadline - millis()) > 0) {
    if (sntp_get_sync_status() == SNTP_SYNC_STATUS_COMPLETED) {
      completed = true;
      break;
    }
    delay(100);
  }

  const time_t now = time(nullptr);
  if (!completed || !app_clock::isSupportedEpoch(now)) {
    error = "NTP로 현재 시간을 확인하지 못했습니다.";
    return false;
  }

  tm utc{};
  gmtime_r(&now, &utc);
  if (M5.Rtc.isEnabled()) M5.Rtc.setDateTime(&utc);
  lastSync = now;
  Serial.printf("NTP synchronized: %04d-%02d-%02d %02d:%02d:%02d UTC\n",
                utc.tm_year + 1900, utc.tm_mon + 1, utc.tm_mday, utc.tm_hour,
                utc.tm_min, utc.tm_sec);
  sntp_stop();
  return true;
}

void shutdownWiFiAndSntp() {
  if (sntp_enabled()) sntp_stop();
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
}

}  // namespace connectivity
