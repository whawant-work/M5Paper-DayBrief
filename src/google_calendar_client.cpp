#include "google_calendar_client.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>

#include <algorithm>
#include <iterator>
#include <string_view>

#include "api_error_policy.h"
#include "app_config.h"
#include "event_projection.h"
#include "rfc3339.h"

namespace {

constexpr size_t kMaximumStoredEvents = 256;
constexpr size_t kMaximumJsonBytes = 128 * 1024;
constexpr size_t kMaximumPages = 20;
constexpr uint16_t kMaximumRequests = 64;
constexpr uint32_t kFetchTimeoutMs = 90 * 1000;
constexpr uint8_t kMaximumTransportAttempts = 3;
constexpr uint32_t kTransportRetryDelayMs = 300;
constexpr uint32_t kWiFiReconnectTimeoutMs = 5 * 1000;

constexpr char kGoogleRootCa[] PROGMEM = R"CERT(
-----BEGIN CERTIFICATE-----
MIIFVzCCAz+gAwIBAgINAgPlk28xsBNJiGuiFzANBgkqhkiG9w0BAQwFADBHMQsw
CQYDVQQGEwJVUzEiMCAGA1UEChMZR29vZ2xlIFRydXN0IFNlcnZpY2VzIExMQzEU
MBIGA1UEAxMLR1RTIFJvb3QgUjEwHhcNMTYwNjIyMDAwMDAwWhcNMzYwNjIyMDAw
MDAwWjBHMQswCQYDVQQGEwJVUzEiMCAGA1UEChMZR29vZ2xlIFRydXN0IFNlcnZp
Y2VzIExMQzEUMBIGA1UEAxMLR1RTIFJvb3QgUjEwggIiMA0GCSqGSIb3DQEBAQUA
A4ICDwAwggIKAoICAQC2EQKLHuOhd5s73L+UPreVp0A8of2C+X0yBoJx9vaMf/vo
27xqLpeXo4xL+Sv2sfnOhB2x+cWX3u+58qPpvBKJXqeqUqv4IyfLpLGcY9vXmX7w
Cl7raKb0xlpHDU0QM+NOsROjyBhsS+z8CZDfnWQpJSMHobTSPS5g4M/SCYe7zUjw
TcLCeoiKu7rPWRnWr4+wB7CeMfGCwcDfLqZtbBkOtdh+JhpFAz2weaSUKK0Pfybl
qAj+lug8aJRT7oM6iCsVlgmy4HqMLnXWnOunVmSPlk9orj2XwoSPwLxAwAtcvfaH
szVsrBhQf4TgTM2S0yDpM7xSma8ytSmzJSq0SPly4cpk9+aCEI3oncKKiPo4Zor8
Y/kB+Xj9e1x3+naH+uzfsQ55lVe0vSbv1gHR6xYKu44LtcXFilWr06zqkUspzBmk
MiVOKvFlRNACzqrOSbTqn3yDsEB750Orp2yjj32JgfpMpf/VjsPOS+C12LOORc92
wO1AK/1TD7Cn1TsNsYqiA94xrcx36m97PtbfkSIS5r762DL8EGMUUXLeXdYWk70p
aDPvOmbsB4om3xPXV2V4J95eSRQAogB/mqghtqmxlbCluQ0WEdrHbEg8QOB+DVrN
VjzRlwW5y0vtOUucxD/SVRNuJLDWcfr0wbrM7Rv1/oFB2ACYPTrIrnqYNxgFlQID
AQABo0IwQDAOBgNVHQ8BAf8EBAMCAYYwDwYDVR0TAQH/BAUwAwEB/zAdBgNVHQ4E
FgQU5K8rJnEaK0gnhS9SZizv8IkTcT4wDQYJKoZIhvcNAQEMBQADggIBAJ+qQibb
C5u+/x6Wki4+omVKapi6Ist9wTrYggoGxval3sBOh2Z5ofmmWJyq+bXmYOfg6LEe
QkEzCzc9zolwFcq1JKjPa7XSQCGYzyI0zzvFIoTgxQ6KfF2I5DUkzps+GlQebtuy
h6f88/qBVRRiClmpIgUxPoLW7ttXNLwzldMXG+gnoot7TiYaelpkttGsN/H9oPM4
7HLwEXWdyzRSjeZ2axfG34arJ45JK3VmgRAhpuo+9K4l/3wV3s6MJT/KYnAK9y8J
ZgfIPxz88NtFMN9iiMG1D53Dn0reWVlHxYciNuaCp+0KueIHoI17eko8cdLiA6Ef
MgfdG+RCzgwARWGAtQsgWSl4vflVy2PFPEz0tv/bal8xa5meLMFrUKTX5hgUvYU/
Z6tGn6D/Qqc6f1zLXbBwHSs09dR2CQzreExZBfMzQsNhFRAbd03OIozUhfJFfbdT
6u9AWpQKXCBfTkBdYiJ23//OYb2MI3jSNwLgjt7RETeJ9r/tSQdirpLsQBqvFAnZ
0E6yove+7u7Y/9waLd64NnHi/Hm3lCXRSHNboTXns5lndcEZOitHTtNCjv0xyBZm
2tIMPNuzjsmhDYAPexZ3FL//2wmUspO8IFgV6dtxQ/PeEMMA3KgqlbbC1j+Qa3bb
bP6MvPJwNQzcmRk13NfIRmPVNnGuV/u3gm3c
-----END CERTIFICATE-----
-----BEGIN CERTIFICATE-----
MIICCTCCAY6gAwIBAgINAgPlwGjvYxqccpBQUjAKBggqhkjOPQQDAzBHMQswCQYD
VQQGEwJVUzEiMCAGA1UEChMZR29vZ2xlIFRydXN0IFNlcnZpY2VzIExMQzEUMBIG
A1UEAxMLR1RTIFJvb3QgUjQwHhcNMTYwNjIyMDAwMDAwWhcNMzYwNjIyMDAwMDAw
WjBHMQswCQYDVQQGEwJVUzEiMCAGA1UEChMZR29vZ2xlIFRydXN0IFNlcnZpY2Vz
IExMQzEUMBIGA1UEAxMLR1RTIFJvb3QgUjQwdjAQBgcqhkjOPQIBBgUrgQQAIgNi
AATzdHOnaItgrkO4NcWBMHtLSZ37wWHO5t5GvWvVYRg1rkDdc/eJkTBa6zzuhXyi
QHY7qca4R9gq55KRanPpsXI5nymfopjTX15YhmUPoYRlBtHci8nHc8iMai/lxKvR
HYqjQjBAMA4GA1UdDwEB/wQEAwIBhjAPBgNVHRMBAf8EBTADAQH/MB0GA1UdDgQW
BBSATNbrdP9JNqPV2Py1PsVq8JQdjDAKBggqhkjOPQQDAwNpADBmAjEA6ED/g94D
9J+uHXqnLrmvT/aDHQ4thQEd0dlq7A/Cr8deVl5c1RxYIigL9zC2L7F8AjEA8GE8
p/SgguMh1YQdc4acLa/KNJvxn7kjNuK8YAOdgLOaVsjh4rsUecrNIdSUtUlD
-----END CERTIFICATE-----
)CERT";

String urlEncode(const String& value) {
  static constexpr char kHex[] = "0123456789ABCDEF";
  String encoded;
  encoded.reserve(value.length() * 3);
  for (size_t i = 0; i < value.length(); ++i) {
    const uint8_t c = static_cast<uint8_t>(value[i]);
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
        (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' ||
        c == '~') {
      encoded += static_cast<char>(c);
    } else {
      encoded += '%';
      encoded += kHex[c >> 4];
      encoded += kHex[c & 0x0F];
    }
  }
  return encoded;
}

bool parseEventEpoch(const String& value, time_t& epoch) {
  int64_t parsed = 0;
  if (!calendar_core::parseRfc3339(
          std::string_view(value.c_str(), value.length()), parsed)) {
    return false;
  }
  const time_t converted = static_cast<time_t>(parsed);
  if (static_cast<int64_t>(converted) != parsed) return false;
  epoch = converted;
  return true;
}

String formatUtcTimestamp(time_t epoch) {
  return String(calendar_core::formatUtcRfc3339(epoch).c_str());
}

CalendarErrorKind toCalendarErrorKind(calendar_core::RetrySemantic semantic) {
  switch (semantic) {
    case calendar_core::RetrySemantic::None:
      return CalendarErrorKind::None;
    case calendar_core::RetrySemantic::Transient:
      return CalendarErrorKind::Transient;
    case calendar_core::RetrySemantic::Authentication:
      return CalendarErrorKind::Authentication;
    case calendar_core::RetrySemantic::Configuration:
      return CalendarErrorKind::Configuration;
    case calendar_core::RetrySemantic::NonRetryable:
      return CalendarErrorKind::NonRetryable;
  }
  return CalendarErrorKind::NonRetryable;
}

struct ParsedApiError {
  CalendarErrorKind kind;
  String message;
};

enum class BodyReadStatus {
  Ok,
  Timeout,
  TooLarge,
  Incomplete,
  NoMemory,
};

struct BodyReadResult {
  BodyReadStatus status = BodyReadStatus::Ok;
  String body;
};

bool deadlineReached(uint32_t deadline) {
  return static_cast<int32_t>(millis() - deadline) >= 0;
}

uint32_t boundedTimeout(uint32_t deadline, uint32_t maximumMs) {
  const int32_t remaining = static_cast<int32_t>(deadline - millis());
  if (remaining <= 0) return 1;
  return std::min<uint32_t>(maximumMs, static_cast<uint32_t>(remaining));
}

bool reconnectWiFi(uint32_t fetchDeadline) {
  if (WiFi.status() == WL_CONNECTED) return true;
  WiFi.reconnect();
  const uint32_t timeout =
      boundedTimeout(fetchDeadline, kWiFiReconnectTimeoutMs);
  const uint32_t reconnectDeadline = millis() + timeout;
  while (WiFi.status() != WL_CONNECTED &&
         static_cast<int32_t>(reconnectDeadline - millis()) > 0 &&
         !deadlineReached(fetchDeadline)) {
    delay(100);
  }
  Serial.printf("WiFi reconnect: status=%d, IP=%s, RSSI=%d\n",
                WiFi.status(), WiFi.localIP().toString().c_str(), WiFi.RSSI());
  return WiFi.status() == WL_CONNECTED;
}

void waitBeforeTransportRetry(uint8_t failedAttempt,
                              uint32_t fetchDeadline) {
  const uint32_t delayMs = kTransportRetryDelayMs * failedAttempt;
  const int32_t remaining = static_cast<int32_t>(fetchDeadline - millis());
  if (remaining > 1) {
    delay(std::min<uint32_t>(delayMs, static_cast<uint32_t>(remaining - 1)));
  }
}

// Reading the raw stream keeps both the 128 KiB cap and per-request deadline
// enforceable. Callers use HTTP/1.0, so unknown-length bodies end on close.
BodyReadResult readBoundedBody(HTTPClient& http, uint32_t deadline) {
  BodyReadResult result;
  const int expectedLength = http.getSize();
  if (expectedLength > static_cast<int>(kMaximumJsonBytes)) {
    result.status = BodyReadStatus::TooLarge;
    return result;
  }
  if (expectedLength > 0) {
    if (!result.body.reserve(expectedLength)) {
      result.status = BodyReadStatus::NoMemory;
      return result;
    }
  } else {
    if (!result.body.reserve(4096)) {
      result.status = BodyReadStatus::NoMemory;
      return result;
    }
  }

  WiFiClient* stream = http.getStreamPtr();
  if (stream == nullptr) {
    if (expectedLength != 0) result.status = BodyReadStatus::Incomplete;
    return result;
  }
  char buffer[512];
  size_t received = 0;
  while ((expectedLength < 0 || received < static_cast<size_t>(expectedLength)) &&
         (stream->connected() || stream->available() > 0)) {
    if (deadlineReached(deadline)) {
      result.status = BodyReadStatus::Timeout;
      return result;
    }
    const int available = stream->available();
    if (available <= 0) {
      delay(10);
      continue;
    }
    const size_t toRead = std::min<size_t>(available, sizeof(buffer));
    const int count = stream->read(reinterpret_cast<uint8_t*>(buffer), toRead);
    if (count <= 0) {
      delay(1);
      continue;
    }
    received += count;
    if (received > kMaximumJsonBytes) {
      result.status = BodyReadStatus::TooLarge;
      return result;
    }
    if (!result.body.concat(buffer, static_cast<unsigned int>(count))) {
      result.status = BodyReadStatus::NoMemory;
      return result;
    }
  }

  if (expectedLength >= 0 &&
      received != static_cast<size_t>(expectedLength)) {
    result.status = BodyReadStatus::Incomplete;
  }
  return result;
}

ParsedApiError parseApiError(const String& body, int statusCode,
                             bool oauth = false) {
  String message;
  String reason;
  DynamicJsonDocument doc(8192);
  if (deserializeJson(doc, body) == DeserializationError::Ok) {
    const char* simpleError = doc["error"].as<const char*>();
    if (simpleError != nullptr) reason = String(simpleError);

    message = String(doc["error"]["message"] | "");
    if (message.isEmpty()) message = String(doc["error_description"] | "");
    if (message.isEmpty()) message = reason;

    if (reason.isEmpty()) {
      reason = String(doc["error"]["errors"][0]["reason"] | "");
    }
    if (reason.isEmpty()) {
      reason = String(doc["error"]["details"][0]["reason"] | "");
    }
  }
  Serial.printf("Google API error: HTTP %d, reason=%s, message=%s\n",
                statusCode, reason.c_str(), message.c_str());

  String lowerMessage = message;
  lowerMessage.toLowerCase();
  const CalendarErrorKind classifiedKind = toCalendarErrorKind(
      calendar_core::classifyApiError(
          statusCode, std::string_view(reason.c_str(), reason.length()),
          std::string_view(lowerMessage.c_str(), lowerMessage.length()), oauth));
  if (statusCode == HTTP_CODE_TOO_MANY_REQUESTS) {
    return {classifiedKind,
            "Google API 요청이 너무 많습니다. 잠시 후 다시 시도하세요."};
  }
  if (statusCode >= 500) {
    return {classifiedKind,
            "Google 서버가 일시적으로 응답하지 않습니다."};
  }
  if (statusCode == HTTP_CODE_REQUEST_TIMEOUT ||
      reason == "rateLimitExceeded" || reason == "userRateLimitExceeded" ||
      reason == "quotaExceeded" ||
      (oauth && reason == "temporarily_unavailable")) {
    return {classifiedKind,
            "Google 서비스가 일시적으로 요청을 처리하지 못했습니다."};
  }
  if (reason == "accessNotConfigured" || reason == "SERVICE_DISABLED" ||
      lowerMessage.indexOf("has not been used") >= 0 ||
      lowerMessage.indexOf("disabled") >= 0) {
    return {classifiedKind,
            "Google Cloud에서 Calendar API를 활성화하세요."};
  }
  if (oauth &&
      (reason == "invalid_client" || reason == "unauthorized_client")) {
    return {classifiedKind,
            "Google OAuth 클라이언트 설정을 확인하세요."};
  }
  if (statusCode == HTTP_CODE_UNAUTHORIZED ||
      (oauth && reason == "invalid_grant")) {
    return {classifiedKind,
            "Google 인증이 유효하지 않습니다. PC 인증을 다시 실행하세요."};
  }
  if (reason == "insufficientPermissions" ||
      lowerMessage.indexOf("insufficient authentication scopes") >= 0) {
    return {classifiedKind,
            "Calendar 읽기 권한이 없습니다. PC 인증을 다시 실행하세요."};
  }
  if (reason == "dailyLimitExceeded") {
    return {classifiedKind,
            "Google Calendar API 할당량을 초과했습니다."};
  }
  if (statusCode == HTTP_CODE_FORBIDDEN && reason == "forbidden") {
    return {classifiedKind,
            "Google 계정 또는 Workspace 관리자가 접근을 차단했습니다."};
  }
  String koreanMessage = "Google API 오류가 발생했습니다. (HTTP " +
                         String(statusCode) + ")";
  if (!message.isEmpty()) koreanMessage += " " + message;
  return {classifiedKind, koreanMessage};
}

String transportError(int errorCode) {
  String detail = HTTPClient::errorToString(errorCode);
  if (detail.isEmpty()) detail = "unknown transport error";
  return detail + " (" + String(errorCode) + ")";
}

size_t jsonCapacity(const String& body) {
  const size_t requested = body.length() * 2 + 4096;
  return std::max<size_t>(16384,
                          std::min<size_t>(requested, kMaximumJsonBytes));
}

}  // namespace

CalendarFetchResult GoogleCalendarClient::fetchDay(time_t dayStart,
                                                     time_t dayEnd) {
  CalendarFetchResult result;
  result.events.reserve(kMaximumStoredEvents);
  fetchDeadlineMs_ = millis() + kFetchTimeoutMs;
  requestCount_ = 0;

  ClientError requestError;
  if (accessToken_.isEmpty()) {
    requestError = refreshAccessToken();
    if (!requestError.ok()) {
      result.errorKind = requestError.kind;
      result.error = requestError.message;
      return result;
    }
  }

  if (selectedCalendars_.empty()) {
    std::vector<CalendarInfo> calendars;
    calendars.reserve(16);
    requestError = fetchSelectedCalendars(calendars);
    if (!requestError.ok()) {
      result.errorKind = requestError.kind;
      result.error = requestError.message;
      return result;
    }
    selectedCalendars_ = std::move(calendars);
  }
  const std::vector<CalendarInfo>& calendars = selectedCalendars_;

  int successfulCalendarCount = 0;
  ClientError firstCalendarError;
  // Calendar List order is policy: earlier selected calendars consume the
  // fixed 256-event storage budget first.
  for (size_t calendarIndex = 0; calendarIndex < calendars.size();
       ++calendarIndex) {
    if (result.events.size() >= kMaximumStoredEvents) {
      result.omittedCountIsLowerBound = true;
      break;
    }
    const CalendarInfo& calendar = calendars[calendarIndex];
    std::vector<CalendarEvent> calendarEvents;
    int omittedEventCount = 0;
    const size_t remainingCapacity =
        result.events.size() < kMaximumStoredEvents
            ? kMaximumStoredEvents - result.events.size()
            : 0;
    calendarEvents.reserve(std::min<size_t>(remainingCapacity, 50));
    const ClientError calendarError =
        fetchCalendarEvents(calendar, dayStart, dayEnd, remainingCapacity,
                            calendarEvents, omittedEventCount,
                            result.omittedCountIsLowerBound);
    if (!calendarError.ok()) {
      ++result.failedCalendarCount;
      if (calendarError.kind == CalendarErrorKind::Transient) {
        result.hasRetryablePartialFailure = true;
      }
      Serial.printf("Calendar fetch failed (%s): %s\n",
                    calendar.displayName.c_str(),
                      calendarError.message.c_str());
      // If all calendars fail, prefer a transient error so the overall result
      // retains the most useful retry decision.
      if (firstCalendarError.ok() ||
          (calendarError.kind == CalendarErrorKind::Transient &&
           firstCalendarError.kind != CalendarErrorKind::Transient)) {
        firstCalendarError = calendarError;
      }
    } else {
      ++successfulCalendarCount;
      result.omittedEventCount += omittedEventCount;
      result.events.insert(result.events.end(),
                           std::make_move_iterator(calendarEvents.begin()),
                           std::make_move_iterator(calendarEvents.end()));
    }
  }

  if (!calendars.empty() && successfulCalendarCount == 0) {
    result.errorKind = firstCalendarError.kind;
    result.error = "선택된 달력의 일정을 하나도 불러오지 못했습니다.";
    if (!firstCalendarError.message.isEmpty()) {
      result.error += " " + firstCalendarError.message;
    }
    return result;
  }

  if (calendars.empty()) {
    result.errorKind = CalendarErrorKind::Configuration;
    result.error = "Google Calendar에서 선택된 달력이 없습니다.";
    return result;
  }

  std::sort(result.events.begin(), result.events.end(),
            [](const CalendarEvent& left, const CalendarEvent& right) {
              if (left.allDay != right.allDay) return left.allDay;
              if (left.timeKnown != right.timeKnown) return left.timeKnown;
              if (left.startMinute != right.startMinute) {
                return left.startMinute < right.startMinute;
              }
              if (left.endMinute != right.endMinute) {
                return left.endMinute < right.endMinute;
              }
              return left.title.compareTo(right.title) < 0;
            });
  return result;
}

GoogleCalendarClient::ClientError GoogleCalendarClient::refreshAccessToken() {
  if (GOOGLE_CLIENT_ID[0] == '\0' || GOOGLE_REFRESH_TOKEN[0] == '\0') {
    return {CalendarErrorKind::Configuration,
            "Google OAuth 인증 정보가 설정되지 않았습니다."};
  }

  String form = "client_id=" + urlEncode(GOOGLE_CLIENT_ID) +
                "&refresh_token=" + urlEncode(GOOGLE_REFRESH_TOKEN) +
                "&grant_type=refresh_token";
  if (GOOGLE_CLIENT_SECRET[0] != '\0') {
    form += "&client_secret=" + urlEncode(GOOGLE_CLIENT_SECRET);
  }

  for (uint8_t attempt = 1; attempt <= kMaximumTransportAttempts; ++attempt) {
    if (!consumeRequestBudget()) {
      return {CalendarErrorKind::Transient,
              "Calendar 조회 시간 또는 요청 한도를 초과했습니다."};
    }
    if (!reconnectWiFi(fetchDeadlineMs_)) {
      Serial.printf("OAuth attempt %u/%u: WiFi is disconnected.\n", attempt,
                    kMaximumTransportAttempts);
      if (attempt < kMaximumTransportAttempts &&
          !deadlineReached(fetchDeadlineMs_)) {
        waitBeforeTransportRetry(attempt, fetchDeadlineMs_);
        continue;
      }
      return {CalendarErrorKind::Transient,
              "WiFi 재연결 후에도 OAuth 서버에 연결하지 못했습니다."};
    }

    WiFiClientSecure tls;
    tls.setCACert(kGoogleRootCa);
    const uint32_t requestTimeout =
        boundedTimeout(fetchDeadlineMs_, 20 * 1000);
    const uint32_t requestDeadline = millis() + requestTimeout;
    tls.setHandshakeTimeout(std::max<uint32_t>(1, requestTimeout / 1000));

    HTTPClient http;
    http.useHTTP10(true);
    http.setConnectTimeout(requestTimeout);
    http.setTimeout(requestTimeout);
    if (!http.begin(tls, "https://oauth2.googleapis.com/token")) {
      Serial.printf("OAuth attempt %u/%u setup failed.\n", attempt,
                    kMaximumTransportAttempts);
      if (attempt < kMaximumTransportAttempts &&
          !deadlineReached(fetchDeadlineMs_)) {
        waitBeforeTransportRetry(attempt, fetchDeadlineMs_);
        continue;
      }
      return {CalendarErrorKind::Transient,
              "OAuth 서버 연결을 시작하지 못했습니다."};
    }
    http.addHeader("Content-Type", "application/x-www-form-urlencoded");

    const int statusCode = http.POST(form);
    if (deadlineReached(fetchDeadlineMs_)) {
      http.end();
      return {CalendarErrorKind::Transient,
              "Calendar 조회 시간이 90초를 초과했습니다."};
    }
    if (statusCode < 0) {
      http.end();
      Serial.printf("OAuth attempt %u/%u failed: %s\n", attempt,
                    kMaximumTransportAttempts,
                    transportError(statusCode).c_str());
      if (attempt < kMaximumTransportAttempts &&
          !deadlineReached(fetchDeadlineMs_)) {
        waitBeforeTransportRetry(attempt, fetchDeadlineMs_);
        continue;
      }
      return {CalendarErrorKind::Transient,
              "OAuth 최대 3회 연결 실패: " + transportError(statusCode)};
    }

    const BodyReadResult bodyResult = readBoundedBody(http, requestDeadline);
    http.end();
    if (bodyResult.status != BodyReadStatus::Ok) {
      const bool retryableBodyFailure =
          bodyResult.status == BodyReadStatus::Timeout ||
          bodyResult.status == BodyReadStatus::Incomplete;
      if (retryableBodyFailure && attempt < kMaximumTransportAttempts &&
          !deadlineReached(fetchDeadlineMs_)) {
        Serial.printf("OAuth attempt %u/%u response was incomplete.\n",
                      attempt, kMaximumTransportAttempts);
        waitBeforeTransportRetry(attempt, fetchDeadlineMs_);
        continue;
      }
      if (bodyResult.status == BodyReadStatus::TooLarge) {
        return {CalendarErrorKind::NonRetryable,
                "OAuth 응답이 허용된 크기(128KiB)를 초과했습니다."};
      }
      if (bodyResult.status == BodyReadStatus::NoMemory) {
        return {CalendarErrorKind::Transient,
                "기기 메모리가 부족하여 OAuth 응답을 저장하지 못했습니다."};
      }
      return {CalendarErrorKind::Transient,
              "OAuth 응답 수신이 완료되지 않았습니다."};
    }
    const String& body = bodyResult.body;
    if (statusCode != HTTP_CODE_OK) {
      const ParsedApiError parsed = parseApiError(body, statusCode, true);
      return {parsed.kind, "Google OAuth 오류: " + parsed.message};
    }

    DynamicJsonDocument doc(jsonCapacity(body));
    const DeserializationError jsonError = deserializeJson(doc, body);
    if (jsonError) {
      return {jsonError == DeserializationError::NoMemory
                  ? CalendarErrorKind::Transient
                  : CalendarErrorKind::NonRetryable,
              "OAuth 응답을 읽지 못했습니다."};
    }
    accessToken_ = String(doc["access_token"] | "");
    if (accessToken_.isEmpty()) {
      return {CalendarErrorKind::Authentication,
              "OAuth 응답에 access token이 없습니다."};
    }
    return {};
  }
  return {CalendarErrorKind::Transient, "OAuth 서버에 연결하지 못했습니다."};
}

GoogleCalendarClient::ClientError GoogleCalendarClient::fetchSelectedCalendars(
    std::vector<CalendarInfo>& calendars) {
  String pageToken;
  std::vector<String> seenPageTokens;
  seenPageTokens.reserve(kMaximumPages);
  // Calendar List pagination is all-or-nothing: never use a silently partial
  // selected-calendar list when the 20-page firmware policy is exceeded.
  for (size_t page = 0; page < kMaximumPages; ++page) {
    String url =
        "https://www.googleapis.com/calendar/v3/users/me/calendarList"
        "?maxResults=250&showHidden=true&fields=" +
        urlEncode("nextPageToken,items(id,summary,selected)");
    if (!pageToken.isEmpty()) url += "&pageToken=" + urlEncode(pageToken);

    HttpResult response = getJson(url);
    if (!response.error.ok()) {
      response.error.message = "달력 목록 연결 실패: " +
                               response.error.message;
      return response.error;
    }
    if (response.statusCode != HTTP_CODE_OK) {
      const ParsedApiError parsed =
          parseApiError(response.body, response.statusCode);
      return {parsed.kind, "달력 목록 오류: " + parsed.message};
    }

    DynamicJsonDocument doc(jsonCapacity(response.body));
    const DeserializationError jsonError =
        deserializeJson(doc, response.body);
    if (jsonError) {
      return {jsonError == DeserializationError::NoMemory
                  ? CalendarErrorKind::Transient
                   : CalendarErrorKind::NonRetryable,
              "달력 목록 응답을 읽지 못했습니다."};
    }
    for (JsonObject item : doc["items"].as<JsonArray>()) {
      if (!(item["selected"] | false)) continue;
      CalendarInfo calendar;
      calendar.id = String(item["id"] | "");
      calendar.displayName = String(item["summary"] | "이름 없는 달력");
      if (!calendar.id.isEmpty()) calendars.push_back(std::move(calendar));
    }
    const String nextPageToken = String(doc["nextPageToken"] | "");
    if (nextPageToken.isEmpty()) return {};
    if (std::find(seenPageTokens.begin(), seenPageTokens.end(),
                  nextPageToken) != seenPageTokens.end()) {
      return {CalendarErrorKind::Transient,
              "달력 목록 페이지 토큰이 반복되었습니다."};
    }
    seenPageTokens.push_back(nextPageToken);
    pageToken = nextPageToken;
  }

  return {CalendarErrorKind::NonRetryable,
           "달력 목록이 20페이지를 초과했습니다."};
}

GoogleCalendarClient::ClientError GoogleCalendarClient::fetchCalendarEvents(
    const CalendarInfo& calendar, time_t dayStart, time_t dayEnd,
    size_t maxEvents, std::vector<CalendarEvent>& events,
    int& omittedEventCount, bool& omittedCountIsLowerBound) {
  String pageToken;
  std::vector<String> seenPageTokens;
  seenPageTokens.reserve(kMaximumPages);
  // One calendar is all-or-nothing across at most 20 pages; the caller only
  // merges this local vector after every required page succeeds.
  for (size_t page = 0; page < kMaximumPages; ++page) {
    String url = "https://www.googleapis.com/calendar/v3/calendars/" +
                 urlEncode(calendar.id) + "/events?singleEvents=true"
                 "&orderBy=startTime&showDeleted=false&maxResults=50";
    url += "&timeZone=" + urlEncode(app_config::kCalendarTimeZone);
    url += "&timeMin=" + urlEncode(formatUtcTimestamp(dayStart));
    url += "&timeMax=" + urlEncode(formatUtcTimestamp(dayEnd));
    url += "&fields=" +
            urlEncode("nextPageToken,items(status,summary,location,start(date,"
                      "dateTime),end(date,dateTime))");
    if (!pageToken.isEmpty()) url += "&pageToken=" + urlEncode(pageToken);

    HttpResult response = getJson(url);
    if (!response.error.ok()) {
      response.error.message = "일정 연결 실패: " + response.error.message;
      return response.error;
    }
    if (response.statusCode != HTTP_CODE_OK) {
      const ParsedApiError parsed =
          parseApiError(response.body, response.statusCode);
      return {parsed.kind, parsed.message};
    }

    DynamicJsonDocument doc(jsonCapacity(response.body));
    const DeserializationError jsonError =
        deserializeJson(doc, response.body);
    if (jsonError) {
      return {jsonError == DeserializationError::NoMemory
                  ? CalendarErrorKind::Transient
                   : CalendarErrorKind::NonRetryable,
              "일정 응답을 읽지 못했습니다."};
    }

    for (JsonObject item : doc["items"].as<JsonArray>()) {
      if (String(item["status"] | "") == "cancelled") continue;
      CalendarEvent event;
      event.title = String(item["summary"] | "제목 없음");
      event.location = String(item["location"] | "");

      const char* startDate = item["start"]["date"].as<const char*>();
      if (startDate != nullptr) {
        event.allDay = true;
        event.startMinute = 0;
        event.endMinute = 24 * 60;
        if (events.size() < maxEvents) {
          events.push_back(std::move(event));
        } else {
          ++omittedEventCount;
        }
        continue;
      }

      const String startValue = String(item["start"]["dateTime"] | "");
      const String endValue = String(item["end"]["dateTime"] | "");
      time_t startEpoch, endEpoch;
      if (!parseEventEpoch(startValue, startEpoch) ||
          !parseEventEpoch(endValue, endEpoch)) {
        event.timeKnown = false;
        Serial.printf("Event with unknown time retained from %s\n",
                      calendar.displayName.c_str());
        if (events.size() < maxEvents) {
          events.push_back(std::move(event));
        } else {
          ++omittedEventCount;
        }
        continue;
      }
      const calendar_core::EventProjection projection =
          calendar_core::projectEventToDay(startEpoch, endEpoch, dayStart,
                                           dayEnd);
      if (!projection.overlaps) {
        Serial.printf("Out-of-range event in %s\n",
                      calendar.displayName.c_str());
        ++omittedEventCount;
        continue;
      }
      event.startsBeforeRequestedDay = projection.startsBeforeRequestedDay;
      event.endsAfterRequestedDay = projection.endsAfterRequestedDay;
      event.startMinute = static_cast<int>(projection.clippedStartMinute);
      event.endMinute = static_cast<int>(projection.clippedEndMinute);
      if (events.size() < maxEvents) {
        events.push_back(std::move(event));
      } else {
        ++omittedEventCount;
      }
    }
    const String nextPageToken = String(doc["nextPageToken"] | "");
    if (nextPageToken.isEmpty()) return {};
    if (events.size() >= maxEvents) {
      omittedCountIsLowerBound = true;
      return {};
    }
    if (std::find(seenPageTokens.begin(), seenPageTokens.end(),
                  nextPageToken) != seenPageTokens.end()) {
      return {CalendarErrorKind::Transient,
              "일정 페이지 토큰이 반복되었습니다."};
    }
    seenPageTokens.push_back(nextPageToken);
    pageToken = nextPageToken;
  }
  return {CalendarErrorKind::NonRetryable,
           "일정 목록이 20페이지를 초과했습니다."};
}

GoogleCalendarClient::HttpResult GoogleCalendarClient::getJson(
    const String& url) {
  uint8_t transportAttempt = 0;
  bool refreshedAccessToken = false;
  while (true) {
    ++transportAttempt;
    if (!consumeRequestBudget()) {
      return {HTTPC_ERROR_READ_TIMEOUT, "",
              {CalendarErrorKind::Transient,
               "Calendar 조회 시간 또는 요청 한도를 초과했습니다."}};
    }
    if (!reconnectWiFi(fetchDeadlineMs_)) {
      Serial.printf("Google API attempt %u/%u: WiFi is disconnected.\n",
                    transportAttempt, kMaximumTransportAttempts);
      if (transportAttempt < kMaximumTransportAttempts &&
          !deadlineReached(fetchDeadlineMs_)) {
        waitBeforeTransportRetry(transportAttempt, fetchDeadlineMs_);
        continue;
      }
      return {HTTPC_ERROR_NOT_CONNECTED, "",
              {CalendarErrorKind::Transient,
               "WiFi 재연결 후에도 Google API에 연결하지 못했습니다."}};
    }

    WiFiClientSecure tls;
    tls.setCACert(kGoogleRootCa);
    const uint32_t requestTimeout =
        boundedTimeout(fetchDeadlineMs_, 30 * 1000);
    const uint32_t requestDeadline = millis() + requestTimeout;
    tls.setHandshakeTimeout(std::max<uint32_t>(1, requestTimeout / 1000));

    HTTPClient http;
    http.useHTTP10(true);
    http.setConnectTimeout(requestTimeout);
    http.setTimeout(requestTimeout);
    if (!http.begin(tls, url)) {
      const int errorCode = HTTPC_ERROR_NO_HTTP_SERVER;
      Serial.printf("Google API attempt %u/%u setup failed: %s\n",
                    transportAttempt, kMaximumTransportAttempts,
                    transportError(errorCode).c_str());
      if (transportAttempt < kMaximumTransportAttempts &&
          !deadlineReached(fetchDeadlineMs_)) {
        waitBeforeTransportRetry(transportAttempt, fetchDeadlineMs_);
        continue;
      }
      return {errorCode, "",
              {CalendarErrorKind::Transient,
               "Google API 최대 3회 연결 실패: " +
                   transportError(errorCode)}};
    }
    http.addHeader("Authorization", "Bearer " + accessToken_);
    const int statusCode = http.GET();
    if (deadlineReached(fetchDeadlineMs_)) {
      http.end();
      return {HTTPC_ERROR_READ_TIMEOUT, "",
              {CalendarErrorKind::Transient,
               "Calendar 조회 시간이 90초를 초과했습니다."}};
    }
    if (statusCode < 0) {
      http.end();
      Serial.printf(
          "Google API attempt %u/%u failed: %s, WiFi status=%d, RSSI=%d, "
          "free heap=%u\n",
          transportAttempt, kMaximumTransportAttempts,
          transportError(statusCode).c_str(), WiFi.status(), WiFi.RSSI(),
          static_cast<unsigned>(ESP.getFreeHeap()));
      if (transportAttempt < kMaximumTransportAttempts &&
          !deadlineReached(fetchDeadlineMs_)) {
        waitBeforeTransportRetry(transportAttempt, fetchDeadlineMs_);
        continue;
      }
      return {statusCode, "",
              {CalendarErrorKind::Transient,
               "Google API 최대 3회 연결 실패: " +
                   transportError(statusCode)}};
    }
    if (statusCode == HTTP_CODE_UNAUTHORIZED && !refreshedAccessToken) {
      http.end();
      const ClientError refreshError = refreshAccessToken();
      if (!refreshError.ok()) return {statusCode, "", refreshError};
      refreshedAccessToken = true;
      transportAttempt = 0;
      continue;
    }

    BodyReadResult bodyResult = readBoundedBody(http, requestDeadline);
    http.end();
    if (bodyResult.status != BodyReadStatus::Ok) {
      if ((bodyResult.status == BodyReadStatus::Timeout ||
           bodyResult.status == BodyReadStatus::Incomplete) &&
          transportAttempt < kMaximumTransportAttempts &&
          !deadlineReached(fetchDeadlineMs_)) {
        Serial.printf("Google API attempt %u/%u returned an incomplete body.\n",
                      transportAttempt, kMaximumTransportAttempts);
        waitBeforeTransportRetry(transportAttempt, fetchDeadlineMs_);
        continue;
      }
      if (bodyResult.status == BodyReadStatus::TooLarge) {
        return {statusCode, "",
                 {CalendarErrorKind::NonRetryable,
                 "Google API 응답이 허용된 크기(128KiB)를 초과했습니다."}};
      }
      if (bodyResult.status == BodyReadStatus::NoMemory) {
        return {statusCode, "",
                {CalendarErrorKind::Transient,
                 "기기 메모리가 부족하여 Google API 응답을 저장하지 "
                 "못했습니다."}};
      }
      return {statusCode, "",
              {CalendarErrorKind::Transient,
               "Google API 응답 수신이 완료되지 않았습니다."}};
    }
    return {statusCode, std::move(bodyResult.body), {}};
  }
}

bool GoogleCalendarClient::consumeRequestBudget() {
  if (deadlineReached(fetchDeadlineMs_) || requestCount_ >= kMaximumRequests) {
    return false;
  }
  ++requestCount_;
  return true;
}
