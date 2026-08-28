#include "daybrief_cache.h"

#include <ArduinoJson.h>
#include <FS.h>
#include <LittleFS.h>

#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <utility>

#include "news_rss_parser.h"

namespace {

constexpr int kWeatherSchemaVersion = 2;
constexpr int kNewsSchemaVersion = 2;
constexpr size_t kMaximumWeatherJsonBytes = 4096;
constexpr size_t kMaximumNewsJsonBytes = 16 * 1024;
constexpr size_t kWeatherDocumentCapacity = 4096;
constexpr size_t kNewsDocumentCapacity = 20 * 1024;
constexpr size_t kMaximumSourceNameBytes = 128;
constexpr size_t kMaximumLocationNameBytes = 128;
constexpr size_t kMaximumConditionBytes = 64;
constexpr size_t kMaximumBaseDateBytes = 16;
constexpr size_t kMaximumBaseTimeBytes = 8;
constexpr size_t kMaximumHeadlineTitleBytes = 512;
constexpr size_t kMaximumHeadlineSourceBytes = 128;
constexpr size_t kMaximumHeadlineGuidBytes = 1024;
constexpr size_t kMaximumDirectoryEntries = 256;
constexpr char kLatestNewsPath[] = "/news_latest.json";

enum class CacheKind { Weather, News };

struct CacheEntry {
  CacheKind kind = CacheKind::Weather;
  int32_t dayKey = 0;
};

int64_t daysFromCivil(int year, unsigned month, unsigned day) {
  year -= month <= 2;
  const int era = (year >= 0 ? year : year - 399) / 400;
  const unsigned yearOfEra = static_cast<unsigned>(year - era * 400);
  const unsigned dayOfYear =
      (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
  const unsigned dayOfEra =
      yearOfEra * 365 + yearOfEra / 4 - yearOfEra / 100 + dayOfYear;
  return era * 146097 + static_cast<int>(dayOfEra) - 719468;
}

void civilFromDays(int64_t days, int& year, unsigned& month, unsigned& day) {
  days += 719468;
  const int64_t era = (days >= 0 ? days : days - 146096) / 146097;
  const unsigned dayOfEra = static_cast<unsigned>(days - era * 146097);
  const unsigned yearOfEra =
      (dayOfEra - dayOfEra / 1460 + dayOfEra / 36524 -
       dayOfEra / 146096) /
      365;
  year = static_cast<int>(yearOfEra) + static_cast<int>(era) * 400;
  const unsigned dayOfYear =
      dayOfEra - (365 * yearOfEra + yearOfEra / 4 - yearOfEra / 100);
  const unsigned monthPrime = (5 * dayOfYear + 2) / 153;
  day = dayOfYear - (153 * monthPrime + 2) / 5 + 1;
  month = monthPrime + (monthPrime < 10 ? 3 : -9);
  year += month <= 2;
}

bool dayKeyToSerial(int32_t dayKey, int64_t& serial) {
  if (dayKey < 10101 || dayKey > 99991231) return false;
  const int year = dayKey / 10000;
  const unsigned month = static_cast<unsigned>((dayKey / 100) % 100);
  const unsigned day = static_cast<unsigned>(dayKey % 100);
  if (month < 1 || month > 12 || day < 1 || day > 31) return false;

  serial = daysFromCivil(year, month, day);
  int roundTripYear;
  unsigned roundTripMonth;
  unsigned roundTripDay;
  civilFromDays(serial, roundTripYear, roundTripMonth, roundTripDay);
  return year == roundTripYear && month == roundTripMonth &&
         day == roundTripDay;
}

bool makePath(CacheKind kind, int32_t dayKey, char* output,
              size_t outputSize) {
  int64_t ignoredSerial;
  if (!dayKeyToSerial(dayKey, ignoredSerial)) return false;
  const char* prefix = kind == CacheKind::Weather ? "weather" : "news";
  const int written = std::snprintf(output, outputSize, "/%s_%08ld.json",
                                    prefix, static_cast<long>(dayKey));
  return written > 0 && static_cast<size_t>(written) < outputSize;
}

bool parseCacheFilename(const char* name, CacheEntry& entry) {
  if (name == nullptr) return false;
  if (*name == '/') ++name;
  if (std::strchr(name, '/') != nullptr) return false;

  const char* digits = nullptr;
  if (std::strncmp(name, "weather_", 8) == 0 &&
      std::strlen(name) == 8 + 8 + 5) {
    entry.kind = CacheKind::Weather;
    digits = name + 8;
  } else if (std::strncmp(name, "news_", 5) == 0 &&
             std::strlen(name) == 5 + 8 + 5) {
    entry.kind = CacheKind::News;
    digits = name + 5;
  } else {
    return false;
  }
  if (std::strcmp(digits + 8, ".json") != 0) return false;

  int32_t dayKey = 0;
  for (size_t i = 0; i < 8; ++i) {
    if (digits[i] < '0' || digits[i] > '9') return false;
    dayKey = dayKey * 10 + (digits[i] - '0');
  }
  int64_t ignoredSerial;
  if (!dayKeyToSerial(dayKey, ignoredSerial)) return false;
  entry.dayKey = dayKey;
  return true;
}

bool boundedString(JsonVariantConst value, size_t maximumBytes,
                   bool requireNonempty = false) {
  if (!value.is<const char*>()) return false;
  const char* text = value.as<const char*>();
  const size_t length = std::strlen(text);
  return length <= maximumBytes && (!requireNonempty || length != 0);
}

bool boundedString(const String& value, size_t maximumBytes,
                   bool requireNonempty = false) {
  return value.length() <= maximumBytes &&
         (!requireNonempty || !value.isEmpty());
}

bool readTime(JsonVariantConst value, time_t& output) {
  if (!value.is<int64_t>()) return false;
  const int64_t parsed = value.as<int64_t>();
  const time_t converted = static_cast<time_t>(parsed);
  if (static_cast<int64_t>(converted) != parsed) return false;
  output = converted;
  return true;
}

bool readMetadata(JsonObjectConst object, int32_t expectedDayKey,
                  SourceMetadata& metadata) {
  if (object.isNull() ||
      !boundedString(object["source"], kMaximumSourceNameBytes, true) ||
      !object["requestedDay"].is<int32_t>() ||
      object["requestedDay"].as<int32_t>() != expectedDayKey ||
      !object["available"].is<bool>() ||
      !object["available"].as<bool>() ||
      !readTime(object["fetchedAt"], metadata.fetchedAt)) {
    return false;
  }
  metadata.sourceName = String(object["source"].as<const char*>());
  metadata.requestedDayKey = expectedDayKey;
  metadata.available = true;
  metadata.fromCache = true;
  return true;
}

bool readLatestNewsMetadata(JsonObjectConst object, time_t now,
                            SourceMetadata& metadata) {
  if (object.isNull() ||
      !boundedString(object["source"], kMaximumSourceNameBytes, true) ||
      !object["available"].is<bool>() ||
      !object["available"].as<bool>() ||
      !readTime(object["fetchedAt"], metadata.fetchedAt) ||
      !daybrief_core::isNewsCacheFresh(static_cast<int64_t>(now),
                                       static_cast<int64_t>(metadata.fetchedAt))) {
    return false;
  }
  metadata.sourceName = String(object["source"].as<const char*>());
  metadata.requestedDayKey = 0;
  metadata.available = true;
  metadata.fromCache = true;
  return true;
}

bool validMetadataForSave(const SourceMetadata& metadata) {
  int64_t ignoredSerial;
  return metadata.available &&
         dayKeyToSerial(metadata.requestedDayKey, ignoredSerial) &&
         boundedString(metadata.sourceName, kMaximumSourceNameBytes, true);
}

bool validLatestNewsMetadataForSave(const SourceMetadata& metadata) {
  return metadata.available && metadata.requestedDayKey == 0 &&
         metadata.fetchedAt > 0 &&
         boundedString(metadata.sourceName, kMaximumSourceNameBytes, true);
}

void writeMetadata(JsonObject object, const SourceMetadata& metadata) {
  object["source"] = metadata.sourceName;
  object["requestedDay"] = metadata.requestedDayKey;
  object["fetchedAt"] = static_cast<int64_t>(metadata.fetchedAt);
  object["available"] = metadata.available;
}

bool hasHeader(JsonObjectConst root, const char* expectedKind,
               int expectedSchemaVersion) {
  return !root.isNull() && root["schema"].is<int>() &&
         root["schema"].as<int>() == expectedSchemaVersion &&
         root["kind"].is<const char*>() &&
         std::strcmp(root["kind"].as<const char*>(), expectedKind) == 0;
}

bool readWeatherCondition(JsonVariantConst value,
                          daybrief_core::WeatherCondition& output) {
  if (!value.is<int>()) return false;
  const int condition = value.as<int>();
  if (condition < static_cast<int>(daybrief_core::WeatherCondition::Unknown) ||
      condition >
          static_cast<int>(daybrief_core::WeatherCondition::SnowFlurry)) {
    return false;
  }
  output = static_cast<daybrief_core::WeatherCondition>(condition);
  return true;
}

bool readDocument(const char* path, size_t maximumBytes,
                  DynamicJsonDocument& document) {
  File file = LittleFS.open(path, FILE_READ);
  if (!file || file.isDirectory() || file.size() == 0 ||
      file.size() > maximumBytes) {
    if (file) file.close();
    return false;
  }
  const DeserializationError error = deserializeJson(
      document, file, DeserializationOption::NestingLimit(6));
  file.close();
  return !error;
}

bool writeDocumentAtomically(const char* path, size_t maximumBytes,
                             const JsonDocument& document) {
  const size_t serializedSize = measureJson(document);
  if (serializedSize == 0 || serializedSize > maximumBytes) return false;

  char temporaryPath[32];
  const int written = std::snprintf(temporaryPath, sizeof(temporaryPath),
                                    "%s.tmp", path);
  if (written <= 0 || static_cast<size_t>(written) >= sizeof(temporaryPath)) {
    return false;
  }
  File file = LittleFS.open(temporaryPath, FILE_WRITE);
  if (!file) return false;
  const size_t bytesWritten = serializeJson(document, file);
  file.flush();
  const bool writeSucceeded = bytesWritten == serializedSize &&
                              file.getWriteError() == 0;
  file.close();
  if (!writeSucceeded) {
    LittleFS.remove(temporaryPath);
    return false;
  }
  if (!LittleFS.rename(temporaryPath, path)) {
    LittleFS.remove(temporaryPath);
    return false;
  }
  return true;
}

bool readRequiredBool(JsonObjectConst object, const char* key, bool& output) {
  if (!object[key].is<bool>()) return false;
  output = object[key].as<bool>();
  return true;
}

bool readRequiredInt(JsonObjectConst object, const char* key, int& output) {
  if (!object[key].is<int>()) return false;
  output = object[key].as<int>();
  return true;
}

}  // namespace

bool DayBriefCache::begin() {
  if (mounted_) return true;
  mounted_ = LittleFS.begin(false);
  if (!mounted_) {
    // This partition only contains disposable API caches. Recover from an old
    // SPIFFS layout or an interrupted write instead of disabling cache forever.
    Serial.println("LittleFS mount failed; formatting DayBrief cache.");
    if (LittleFS.format()) mounted_ = LittleFS.begin(false);
  }
  return mounted_;
}

bool DayBriefCache::loadWeather(int32_t dayKey, WeatherFetchResult& result) {
  char path[24];
  if (!mounted_ ||
      !makePath(CacheKind::Weather, dayKey, path, sizeof(path))) {
    return false;
  }

  DynamicJsonDocument document(kWeatherDocumentCapacity);
  if (!readDocument(path, kMaximumWeatherJsonBytes, document)) return false;
  const JsonObjectConst root = document.as<JsonObjectConst>();
  if (!hasHeader(root, "weather", kWeatherSchemaVersion)) return false;

  WeatherFetchResult loaded;
  if (!readMetadata(root["metadata"].as<JsonObjectConst>(), dayKey,
                    loaded.metadata)) {
    return false;
  }
  const JsonObjectConst weather = root["weather"].as<JsonObjectConst>();
  if (weather.isNull() || !weather["day"].is<int32_t>() ||
      weather["day"].as<int32_t>() != dayKey ||
      !boundedString(weather["location"], kMaximumLocationNameBytes) ||
       !boundedString(weather["condition"], kMaximumConditionBytes) ||
       !readWeatherCondition(weather["conditionKind"],
                             loaded.summary.conditionKind) ||
       !boundedString(weather["baseDate"], kMaximumBaseDateBytes) ||
      !boundedString(weather["baseTime"], kMaximumBaseTimeBytes)) {
    return false;
  }

  WeatherSummary& summary = loaded.summary;
  summary.dayKey = dayKey;
  summary.locationName = String(weather["location"].as<const char*>());
  summary.condition = String(weather["condition"].as<const char*>());
  summary.baseDate = String(weather["baseDate"].as<const char*>());
  summary.baseTime = String(weather["baseTime"].as<const char*>());
  if (!readRequiredBool(weather, "hasTemperature", summary.hasTemperature) ||
      !readRequiredBool(weather, "hasMinimumTemperature",
                        summary.hasMinimumTemperature) ||
      !readRequiredBool(weather, "hasMaximumTemperature",
                        summary.hasMaximumTemperature) ||
      !readRequiredBool(weather, "hasPrecipitationProbability",
                        summary.hasPrecipitationProbability) ||
      !readRequiredBool(weather, "hasHumidity", summary.hasHumidity) ||
      !readRequiredBool(weather, "hasWindSpeed", summary.hasWindSpeed) ||
      !readRequiredInt(weather, "temperatureC", summary.temperatureC) ||
      !readRequiredInt(weather, "minimumTemperatureC",
                       summary.minimumTemperatureC) ||
      !readRequiredInt(weather, "maximumTemperatureC",
                       summary.maximumTemperatureC) ||
      !readRequiredInt(weather, "precipitationProbability",
                       summary.precipitationProbability) ||
      !readRequiredInt(weather, "humidityPercent", summary.humidityPercent) ||
      !weather["windSpeedMs"].is<float>()) {
    return false;
  }
  summary.windSpeedMs = weather["windSpeedMs"].as<float>();
  if (!std::isfinite(summary.windSpeedMs)) return false;

  loaded.errorKind = SourceErrorKind::None;
  loaded.error = "";
  result = std::move(loaded);
  return true;
}

bool DayBriefCache::saveWeather(const WeatherFetchResult& result) {
  const WeatherSummary& summary = result.summary;
  if (!mounted_ || !result.ok() || !validMetadataForSave(result.metadata) ||
      summary.dayKey != result.metadata.requestedDayKey ||
      !boundedString(summary.locationName, kMaximumLocationNameBytes) ||
      !boundedString(summary.condition, kMaximumConditionBytes) ||
      !boundedString(summary.baseDate, kMaximumBaseDateBytes) ||
      !boundedString(summary.baseTime, kMaximumBaseTimeBytes) ||
      !std::isfinite(summary.windSpeedMs)) {
    return false;
  }

  char path[24];
  if (!makePath(CacheKind::Weather, result.metadata.requestedDayKey, path,
                sizeof(path))) {
    return false;
  }
  DynamicJsonDocument document(kWeatherDocumentCapacity);
  JsonObject root = document.to<JsonObject>();
  root["schema"] = kWeatherSchemaVersion;
  root["kind"] = "weather";
  writeMetadata(root.createNestedObject("metadata"), result.metadata);
  JsonObject weather = root.createNestedObject("weather");
  weather["day"] = summary.dayKey;
  weather["location"] = summary.locationName;
  weather["condition"] = summary.condition;
  weather["conditionKind"] = static_cast<int>(summary.conditionKind);
  weather["baseDate"] = summary.baseDate;
  weather["baseTime"] = summary.baseTime;
  weather["hasTemperature"] = summary.hasTemperature;
  weather["hasMinimumTemperature"] = summary.hasMinimumTemperature;
  weather["hasMaximumTemperature"] = summary.hasMaximumTemperature;
  weather["hasPrecipitationProbability"] =
      summary.hasPrecipitationProbability;
  weather["hasHumidity"] = summary.hasHumidity;
  weather["hasWindSpeed"] = summary.hasWindSpeed;
  weather["temperatureC"] = summary.temperatureC;
  weather["minimumTemperatureC"] = summary.minimumTemperatureC;
  weather["maximumTemperatureC"] = summary.maximumTemperatureC;
  weather["precipitationProbability"] = summary.precipitationProbability;
  weather["humidityPercent"] = summary.humidityPercent;
  weather["windSpeedMs"] = summary.windSpeedMs;
  if (document.overflowed()) return false;
  return writeDocumentAtomically(path, kMaximumWeatherJsonBytes, document);
}

bool DayBriefCache::loadNews(time_t now, NewsFetchResult& result) {
  if (!mounted_) return false;
  DynamicJsonDocument document(kNewsDocumentCapacity);
  if (!readDocument(kLatestNewsPath, kMaximumNewsJsonBytes, document)) {
    return false;
  }
  const JsonObjectConst root = document.as<JsonObjectConst>();
  if (!hasHeader(root, "news", kNewsSchemaVersion)) return false;

  NewsFetchResult loaded;
  if (!readLatestNewsMetadata(root["metadata"].as<JsonObjectConst>(), now,
                              loaded.metadata)) {
    return false;
  }
  const JsonObjectConst news = root["news"].as<JsonObjectConst>();
  const JsonArrayConst headlines = news["headlines"].as<JsonArrayConst>();
  if (news.isNull() || !news["sourceItemsTruncated"].is<bool>() ||
      headlines.isNull() || headlines.size() == 0 ||
      headlines.size() > NewsFetchResult::kMaximumHeadlines) {
    return false;
  }
  loaded.sourceItemsTruncated = news["sourceItemsTruncated"].as<bool>();
  loaded.headlines.reserve(headlines.size());
  for (JsonObjectConst item : headlines) {
    if (!boundedString(item["title"], kMaximumHeadlineTitleBytes, true) ||
        !boundedString(item["source"], kMaximumHeadlineSourceBytes) ||
        !boundedString(item["guid"], kMaximumHeadlineGuidBytes)) {
      return false;
    }
    NewsHeadline headline;
    headline.title = String(item["title"].as<const char*>());
    headline.source = String(item["source"].as<const char*>());
    headline.guid = String(item["guid"].as<const char*>());
    if (!readTime(item["publishedAt"], headline.publishedAt)) return false;
    loaded.headlines.push_back(std::move(headline));
  }

  loaded.errorKind = SourceErrorKind::None;
  loaded.error = "";
  result = std::move(loaded);
  return true;
}

bool DayBriefCache::saveNews(const NewsFetchResult& result) {
  if (!mounted_ || !result.ok() ||
      !validLatestNewsMetadataForSave(result.metadata) ||
      result.headlines.empty() ||
      result.headlines.size() > NewsFetchResult::kMaximumHeadlines) {
    return false;
  }
  for (const NewsHeadline& headline : result.headlines) {
    if (!boundedString(headline.title, kMaximumHeadlineTitleBytes, true) ||
        !boundedString(headline.source, kMaximumHeadlineSourceBytes) ||
        !boundedString(headline.guid, kMaximumHeadlineGuidBytes)) {
      return false;
    }
  }

  DynamicJsonDocument document(kNewsDocumentCapacity);
  JsonObject root = document.to<JsonObject>();
  root["schema"] = kNewsSchemaVersion;
  root["kind"] = "news";
  writeMetadata(root.createNestedObject("metadata"), result.metadata);
  JsonObject news = root.createNestedObject("news");
  news["sourceItemsTruncated"] = result.sourceItemsTruncated;
  JsonArray headlines = news.createNestedArray("headlines");
  for (const NewsHeadline& headline : result.headlines) {
    JsonObject item = headlines.createNestedObject();
    item["title"] = headline.title;
    item["source"] = headline.source;
    item["guid"] = headline.guid;
    item["publishedAt"] = static_cast<int64_t>(headline.publishedAt);
  }
  if (document.overflowed()) return false;
  return writeDocumentAtomically(kLatestNewsPath, kMaximumNewsJsonBytes,
                                 document);
}

bool DayBriefCache::prune(int32_t referenceDayKey, uint16_t retentionDays) {
  int64_t referenceSerial;
  if (!mounted_ || !dayKeyToSerial(referenceDayKey, referenceSerial)) {
    return false;
  }

  File root = LittleFS.open("/");
  if (!root || !root.isDirectory()) {
    if (root) root.close();
    return false;
  }

  std::array<CacheEntry, kMaximumDirectoryEntries> staleEntries;
  size_t visited = 0;
  size_t staleCount = 0;
  while (visited < kMaximumDirectoryEntries) {
    File file = root.openNextFile();
    if (!file) break;
    ++visited;
    CacheEntry entry;
    const bool regularFile = !file.isDirectory();
    const bool validName = regularFile && parseCacheFilename(file.name(), entry);
    file.close();
    if (!validName) continue;

    int64_t entrySerial;
    if (!dayKeyToSerial(entry.dayKey, entrySerial)) continue;
    const int64_t ageDays = referenceSerial - entrySerial;
    if (ageDays > static_cast<int64_t>(retentionDays)) {
      staleEntries[staleCount++] = entry;
    }
  }
  root.close();

  bool succeeded = visited < kMaximumDirectoryEntries;
  for (size_t i = 0; i < staleCount; ++i) {
    char path[24];
    if (!makePath(staleEntries[i].kind, staleEntries[i].dayKey, path,
                  sizeof(path)) ||
        !LittleFS.remove(path)) {
      succeeded = false;
    }
  }
  return succeeded;
}
