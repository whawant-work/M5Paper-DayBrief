#include "kma_weather_client.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <StreamString.h>
#include <WiFiClientSecure.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "app_config.h"
#include "kma_gateway_error.h"
#include "weather_projection.h"

namespace {

constexpr size_t kMaximumBodyBytes = 384 * 1024;
constexpr size_t kMaximumJsonBytes = 192 * 1024;
constexpr size_t kMaximumForecastItems = 1000;
constexpr size_t kMaximumServiceKeyBytes = 512;
constexpr size_t kMaximumLocationNameBytes = 64;
constexpr uint32_t kRequestTimeoutMs = 25 * 1000;

// apis.data.go.kr currently chains *.data.go.kr through GlobalSign RSA OV SSL
// CA 2018 to this root (verified 2026-08-25).
constexpr char kGlobalSignRootR3[] PROGMEM = R"CERT(
-----BEGIN CERTIFICATE-----
MIIDXzCCAkegAwIBAgILBAAAAAABIVhTCKIwDQYJKoZIhvcNAQELBQAwTDEgMB4G
A1UECxMXR2xvYmFsU2lnbiBSb290IENBIC0gUjMxEzARBgNVBAoTCkdsb2JhbFNp
Z24xEzARBgNVBAMTCkdsb2JhbFNpZ24wHhcNMDkwMzE4MTAwMDAwWhcNMjkwMzE4
MTAwMDAwWjBMMSAwHgYDVQQLExdHbG9iYWxTaWduIFJvb3QgQ0EgLSBSMzETMBEG
A1UEChMKR2xvYmFsU2lnbjETMBEGA1UEAxMKR2xvYmFsU2lnbjCCASIwDQYJKoZI
hvcNAQEBBQADggEPADCCAQoCggEBAMwldpB5BngiFvXAg7aEyiie/QV2EcWtiHL8
RgJDx7KKnQRfJMsuS+FggkbhUqsMgUdwbN1k0ev1LKMPgj0MK66X17YUhhB5uzsT
gHeMCOFJ0mpiLx9e+pZo34knlTifBtc+ycsmWQ1z3rDI6SYOgxXG71uL0gRgykmm
KPZpO/bLyCiR5Z2KYVc3rHQU3HTgOu5yLy6c+9C7v/U9AOEGM+iCK65TpjoWc4zd
QQ4gOsC0p6Hpsk+QLjJg6VfLuQSSaGjlOCZgdbKfd/+RFO+uIEn8rUAVSNECMWEZ
XriX7613t2Saer9fwRPvm2L7DWzgVGkWqQPabumDk3F2xmmFghcCAwEAAaNCMEAw
DgYDVR0PAQH/BAQDAgEGMA8GA1UdEwEB/wQFMAMBAf8wHQYDVR0OBBYEFI/wS3+o
LkUkrk1Q+mOai97i3Ru8MA0GCSqGSIb3DQEBCwUAA4IBAQBLQNvAUKr+yAzv95ZU
RUm7lgAJQayzE4aGKAczymvmdLm6AC2upArT9fHxD4q/c2dKg8dEe3jgr25sbwMp
jjM5RcOO5LlXbKr8EpbsU8Yt5CRsuZRj+9xTaGdWPoO4zzUhw8lo/s7awlOqzJCK
6fBdRoyV3XpYKBovHd7NADdBj+1EbddTKJd+82cEHhXXipa0095MJ6RMG3NzdvQX
mcIfeg7jLQitChws/zyrVQ4PkX4268NXSb7hLi18YIvDQVETI53O9zJrlAGomecs
Mx86OyXShkDOOyyGeMlhLxS67ttVb9+E7gUJTb0o2HLO02JQZR7rkpeDMdmztcpH
WD9f
-----END CERTIFICATE-----
)CERT";

enum class BodyStatus { Ok, Timeout, TooLarge, Incomplete, NoMemory };

struct BodyResult {
  BodyStatus status = BodyStatus::Ok;
  String body;
};

String urlEncode(const char* value) {
  static constexpr char kHex[] = "0123456789ABCDEF";
  String encoded;
  const size_t length = std::strlen(value);
  encoded.reserve(length * 3);
  for (size_t i = 0; i < length; ++i) {
    const uint8_t c = static_cast<uint8_t>(value[i]);
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
        (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' ||
        c == '~') {
      encoded += static_cast<char>(c);
    } else {
      encoded += '%';
      encoded += kHex[c >> 4];
      encoded += kHex[c & 0x0f];
    }
  }
  return encoded;
}

BodyResult readBoundedBody(HTTPClient& http) {
  BodyResult result;
  const int expected = http.getSize();
  if (expected > static_cast<int>(kMaximumBodyBytes)) {
    result.status = BodyStatus::TooLarge;
    return result;
  }
  // Reserve once: this ESP32 core truncates String's old length to uint16_t
  // while growing, corrupting chunked responses larger than 64 KiB.
  StreamString decoded;
  if (!decoded.reserve(kMaximumBodyBytes)) {
    result.status = BodyStatus::NoMemory;
    return result;
  }
  const int written = http.writeToStream(&decoded);
  if (written < 0) {
    result.status = decoded.length() >= kMaximumBodyBytes
                        ? BodyStatus::TooLarge
                        : BodyStatus::Incomplete;
    return result;
  }
  result.body = std::move(decoded);
  if (result.body.length() > kMaximumBodyBytes) {
    result.body = String();
    result.status = BodyStatus::TooLarge;
  } else if (result.body.isEmpty() && expected != 0) {
    result.status = BodyStatus::Incomplete;
  }
  return result;
}

SourceErrorKind classifyHttp(int status) {
  if (status == HTTP_CODE_UNAUTHORIZED || status == HTTP_CODE_FORBIDDEN) {
    return SourceErrorKind::Authentication;
  }
  if (status == HTTP_CODE_REQUEST_TIMEOUT ||
      status == HTTP_CODE_TOO_MANY_REQUESTS || status >= 500) {
    return SourceErrorKind::Transient;
  }
  return SourceErrorKind::NonRetryable;
}

SourceErrorKind classifyGatewayError(
    daybrief_core::KmaGatewayError error) {
  using daybrief_core::KmaGatewayError;
  switch (error) {
    case KmaGatewayError::DailyQuotaExceeded:
    case KmaGatewayError::RateLimitExceeded:
    case KmaGatewayError::ServiceTimeout:
      return SourceErrorKind::Transient;
    case KmaGatewayError::ServiceKeyMissing:
    case KmaGatewayError::PermissionDenied:
    case KmaGatewayError::UnregisteredServiceKey:
    case KmaGatewayError::ExpiredServiceKey:
      return SourceErrorKind::Authentication;
    case KmaGatewayError::Unknown:
      return SourceErrorKind::NonRetryable;
  }
  return SourceErrorKind::NonRetryable;
}

String gatewayErrorMessage(daybrief_core::KmaGatewayError error) {
  using daybrief_core::KmaGatewayError;
  switch (error) {
    case KmaGatewayError::ServiceKeyMissing:
      return "기상청 서비스 키가 요청에 포함되지 않았습니다.";
    case KmaGatewayError::PermissionDenied:
      return "기상청 API 이용 권한이 없습니다. 활용신청 상태를 확인하세요.";
    case KmaGatewayError::UnregisteredServiceKey:
      return "등록되지 않은 기상청 서비스 키입니다.";
    case KmaGatewayError::ExpiredServiceKey:
      return "기상청 서비스 키가 만료되었습니다. 공공데이터포털에서 갱신하세요.";
    case KmaGatewayError::DailyQuotaExceeded:
      return "기상청 API의 일일 호출량을 초과했습니다.";
    case KmaGatewayError::RateLimitExceeded:
      return "기상청 API의 초당 호출량을 초과했습니다.";
    case KmaGatewayError::ServiceTimeout:
      return "기상청 API 응답 시간이 초과되었습니다.";
    case KmaGatewayError::Unknown:
      return "";
  }
  return "";
}

SourceErrorKind classifyKmaCode(const String& code) {
  if (code == "01" || code == "02" || code == "04" || code == "05" ||
      code == "22") {
    return SourceErrorKind::Transient;
  }
  if (code == "11" || code == "12") return SourceErrorKind::Configuration;
  if (code == "20" || code == "21" || code == "30" || code == "31" ||
      code == "32") {
    return SourceErrorKind::Authentication;
  }
  return SourceErrorKind::NonRetryable;
}

String conditionText(daybrief_core::WeatherCondition condition) {
  using daybrief_core::WeatherCondition;
  switch (condition) {
    case WeatherCondition::Clear:
      return "맑음";
    case WeatherCondition::PartlyCloudy:
      return "구름많음";
    case WeatherCondition::Overcast:
      return "흐림";
    case WeatherCondition::Rain:
      return "비";
    case WeatherCondition::RainAndSnow:
      return "비/눈";
    case WeatherCondition::Snow:
      return "눈";
    case WeatherCondition::Shower:
      return "소나기";
    case WeatherCondition::Raindrops:
      return "빗방울";
    case WeatherCondition::RaindropsAndSnow:
      return "빗방울/눈날림";
    case WeatherCondition::SnowFlurry:
      return "눈날림";
    case WeatherCondition::Unknown:
      return "";
  }
  return "";
}

String fourDigits(int value) {
  char buffer[5];
  snprintf(buffer, sizeof(buffer), "%04d", value);
  return String(buffer);
}

}  // namespace

WeatherFetchResult KmaWeatherClient::fetchDay(int32_t dayKey, time_t now) {
  WeatherFetchResult result;
  result.metadata.sourceName = "기상청 단기예보";
  result.metadata.requestedDayKey = dayKey;
  result.metadata.fetchedAt = now;
  result.summary.dayKey = dayKey;
  result.summary.locationName = app_config::kWeatherLocationName;

  if (!daybrief_core::isValidDayKey(dayKey)) {
    result.errorKind = SourceErrorKind::NonRetryable;
    result.error = "날씨 요청 날짜가 올바르지 않습니다.";
    return result;
  }
  const size_t serviceKeyLength = std::strlen(KMA_SERVICE_KEY);
  if (serviceKeyLength == 0) {
    result.errorKind = SourceErrorKind::Configuration;
    result.error = "KMA_SERVICE_KEY가 설정되지 않았습니다.";
    return result;
  }
  if (serviceKeyLength > kMaximumServiceKeyBytes ||
      std::strlen(app_config::kWeatherLocationName) >
          kMaximumLocationNameBytes ||
      app_config::kWeatherNx < 1 || app_config::kWeatherNx > 149 ||
      app_config::kWeatherNy < 1 || app_config::kWeatherNy > 253) {
    result.errorKind = SourceErrorKind::Configuration;
    result.error = "기상청 위치 또는 서비스 키 설정이 허용 범위를 벗어났습니다.";
    return result;
  }
  const daybrief_core::ForecastBase base =
      daybrief_core::selectEveningForecastBase(static_cast<int64_t>(now),
                                               dayKey);
  if (!base.valid) {
    result.errorKind = SourceErrorKind::NonRetryable;
    result.error = "현재 시각에서 기상청 발표시각을 계산하지 못했습니다.";
    return result;
  }
  result.summary.baseDate = String(base.date);
  result.summary.baseTime = fourDigits(base.time);
  Serial.printf("KMA request: target=%ld base=%ld/%04d grid=%d,%d\n",
                static_cast<long>(dayKey), static_cast<long>(base.date),
                base.time, app_config::kWeatherNx, app_config::kWeatherNy);

  String url;
  if (!url.reserve(1024)) {
    result.errorKind = SourceErrorKind::Transient;
    result.error = "날씨 요청 URL을 위한 메모리가 부족합니다.";
    return result;
  }
  url = "https://apis.data.go.kr/1360000/VilageFcstInfoService_2.0/"
        "getVilageFcst?serviceKey=";
  url += urlEncode(KMA_SERVICE_KEY);
  url += "&pageNo=1&numOfRows=1000&dataType=JSON&base_date=";
  url += String(base.date);
  url += "&base_time=" + fourDigits(base.time);
  url += "&nx=" + String(app_config::kWeatherNx);
  url += "&ny=" + String(app_config::kWeatherNy);
  if (url.length() > 2048) {
    result.errorKind = SourceErrorKind::Configuration;
    result.error = "날씨 요청 URL이 허용된 크기를 초과했습니다.";
    return result;
  }

  WiFiClientSecure tls;
  tls.setCACert(kGlobalSignRootR3);
  tls.setHandshakeTimeout(kRequestTimeoutMs / 1000);
  HTTPClient http;
  http.useHTTP10(true);
  http.setConnectTimeout(kRequestTimeoutMs);
  http.setTimeout(kRequestTimeoutMs);
  if (!http.begin(tls, url)) {
    result.errorKind = SourceErrorKind::Transient;
    result.error = "기상청 HTTPS 연결을 시작하지 못했습니다.";
    return result;
  }
  http.addHeader("Accept", "application/json");
  http.addHeader("Accept-Encoding", "identity");
  const int status = http.GET();
  if (status < 0) {
    http.end();
    result.errorKind = SourceErrorKind::Transient;
    result.error = "기상청 전송 오류: " + HTTPClient::errorToString(status);
    Serial.printf("KMA transport failed: %s\n", result.error.c_str());
    return result;
  }
  BodyResult response = readBoundedBody(http);
  http.end();
  if (response.status != BodyStatus::Ok) {
    result.errorKind = response.status == BodyStatus::TooLarge
                           ? SourceErrorKind::NonRetryable
                           : SourceErrorKind::Transient;
    result.error = response.status == BodyStatus::TooLarge
                       ? "기상청 응답이 384KiB 제한을 초과했습니다."
                        : "기상청 응답을 제한 시간과 메모리 안에서 받지 못했습니다.";
    Serial.printf("KMA response read failed: HTTP %d, status=%d\n", status,
                  static_cast<int>(response.status));
    return result;
  }
  Serial.printf("KMA response: HTTP %d, %u bytes\n", status,
                static_cast<unsigned>(response.body.length()));
  const daybrief_core::KmaGatewayError gatewayError =
      daybrief_core::parseKmaGatewayError(std::string_view(
          response.body.c_str(), response.body.length()));
  if (gatewayError != daybrief_core::KmaGatewayError::Unknown) {
    result.errorKind = classifyGatewayError(gatewayError);
    result.error = gatewayErrorMessage(gatewayError);
    Serial.printf("KMA request failed: HTTP %d, %s\n", status,
                  result.error.c_str());
    return result;
  }
  if (status != HTTP_CODE_OK) {
    result.errorKind = classifyHttp(status);
    result.error = "기상청 HTTP 오류 (" + String(status) + ")";
    Serial.printf("KMA request failed: HTTP %d, %s\n", status,
                  result.error.c_str());
    return result;
  }

  // Parse the small API header separately. Combining this with the 980-item
  // array filter caused ArduinoJson 6 to omit the header on the real response.
  StaticJsonDocument<128> headerFilter;
  headerFilter["response"]["header"]["resultCode"] = true;
  headerFilter["response"]["header"]["resultMsg"] = true;
  StaticJsonDocument<256> headerDocument;
  const DeserializationError headerError = deserializeJson(
      headerDocument, response.body,
      DeserializationOption::Filter(headerFilter),
      DeserializationOption::NestingLimit(12));
  if (headerError) {
    result.errorKind = headerError == DeserializationError::NoMemory
                           ? SourceErrorKind::Transient
                           : SourceErrorKind::NonRetryable;
    result.error = "기상청 응답 헤더를 해석하지 못했습니다.";
    Serial.printf("KMA header parse failed: %s\n", headerError.c_str());
    return result;
  }
  const String resultCode =
      String(headerDocument["response"]["header"]["resultCode"] | "");
  const String resultMessage =
      String(headerDocument["response"]["header"]["resultMsg"] | "");
  Serial.printf("KMA API header: code=%s message=%s\n", resultCode.c_str(),
                resultMessage.c_str());
  if (resultCode == "03") return result;
  if (resultCode != "00") {
    result.errorKind = classifyKmaCode(resultCode);
    result.error = resultCode.isEmpty()
                       ? "기상청 응답에 결과 코드가 없습니다."
                       : "기상청 API 오류 " + resultCode;
    if (!resultMessage.isEmpty() && resultMessage.length() <= 160) {
      result.error += ": " + resultMessage;
    }
    return result;
  }

  StaticJsonDocument<384> filter;
  JsonObject itemFilter =
      filter["response"]["body"]["items"]["item"][0]
          .to<JsonObject>();
  itemFilter["category"] = true;
  itemFilter["fcstDate"] = true;
  itemFilter["fcstTime"] = true;
  itemFilter["fcstValue"] = true;

  DynamicJsonDocument document(kMaximumJsonBytes);
  const DeserializationError jsonError = deserializeJson(
      document, response.body, DeserializationOption::Filter(filter),
      DeserializationOption::NestingLimit(12));
  if (jsonError) {
    result.errorKind = jsonError == DeserializationError::NoMemory
                           ? SourceErrorKind::Transient
                           : SourceErrorKind::NonRetryable;
    result.error = "기상청 JSON 응답을 해석하지 못했습니다.";
    Serial.printf("KMA JSON parse failed: %s\n", jsonError.c_str());
    return result;
  }
  JsonArray items = document["response"]["body"]["items"]["item"].as<JsonArray>();
  if (items.isNull()) return result;
  if (items.size() > kMaximumForecastItems) {
    result.errorKind = SourceErrorKind::NonRetryable;
    result.error = "기상청 예보 항목이 1000개 제한을 초과했습니다.";
    return result;
  }
  std::vector<daybrief_core::ForecastItem> coreItems;
  coreItems.reserve(items.size());
  for (JsonObject item : items) {
    const char* category = item["category"] | "";
    const char* forecastDate = item["fcstDate"] | "";
    const char* forecastTime = item["fcstTime"] | "";
    const char* value = item["fcstValue"] | "";
    if (std::strlen(category) > 4 || std::strlen(forecastDate) != 8 ||
        std::strlen(forecastTime) != 4 || std::strlen(value) > 24) {
      continue;
    }
    coreItems.push_back(
        {category, static_cast<int32_t>(std::strtol(forecastDate, nullptr, 10)),
         static_cast<int>(std::strtol(forecastTime, nullptr, 10)), value});
  }
  const daybrief_core::ProjectedWeather projected =
      daybrief_core::projectWeather(coreItems, dayKey);
  Serial.printf("KMA projection: items=%u available=%s\n",
                static_cast<unsigned>(coreItems.size()),
                projected.available ? "yes" : "no");
  result.metadata.available = projected.available;
  if (!projected.available) return result;

  result.summary.condition = conditionText(projected.condition);
  result.summary.conditionKind = projected.condition;
  result.summary.hasTemperature = projected.hasTemperature;
  result.summary.hasMinimumTemperature = projected.hasMinimumTemperature;
  result.summary.hasMaximumTemperature = projected.hasMaximumTemperature;
  result.summary.hasPrecipitationProbability =
      projected.hasPrecipitationProbability;
  result.summary.hasHumidity = projected.hasHumidity;
  result.summary.hasWindSpeed = projected.hasWindSpeed;
  result.summary.temperatureC = projected.temperatureC;
  result.summary.minimumTemperatureC = projected.minimumTemperatureC;
  result.summary.maximumTemperatureC = projected.maximumTemperatureC;
  result.summary.precipitationProbability =
      projected.precipitationProbability;
  result.summary.humidityPercent = projected.humidityPercent;
  result.summary.windSpeedMs = static_cast<float>(projected.windSpeedMs);
  return result;
}
