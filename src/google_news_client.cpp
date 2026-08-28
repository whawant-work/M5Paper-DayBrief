#include "google_news_client.h"

#include <HTTPClient.h>
#include <StreamString.h>
#include <WiFiClientSecure.h>

#include <algorithm>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "news_rss_parser.h"
#include "weather_projection.h"

namespace {

constexpr size_t kMaximumBodyBytes = 128 * 1024;
constexpr uint32_t kRequestTimeoutMs = 25 * 1000;
constexpr size_t kMaximumItemsPerFeed = 40;
constexpr size_t kMaximumCandidates = 96;
constexpr size_t kCandidatesPerFeed =
    kMaximumCandidates / (static_cast<size_t>(daybrief_core::NewsFeedKind::Business) + 1);

struct FeedSpec {
  const char* url;
  daybrief_core::NewsFeedKind kind;
  const char* name;
};

constexpr FeedSpec kFeeds[] = {
    {"https://news.google.com/rss?hl=ko&gl=KR&ceid=KR:ko",
     daybrief_core::NewsFeedKind::TopStories, "Top Stories"},
    {"https://news.google.com/rss/headlines/section/topic/NATION?hl=ko&gl=KR&ceid=KR:ko",
     daybrief_core::NewsFeedKind::Nation, "NATION"},
    {"https://news.google.com/rss/headlines/section/topic/WORLD?hl=ko&gl=KR&ceid=KR:ko",
     daybrief_core::NewsFeedKind::World, "WORLD"},
    {"https://news.google.com/rss/headlines/section/topic/BUSINESS?hl=ko&gl=KR&ceid=KR:ko",
     daybrief_core::NewsFeedKind::Business, "BUSINESS"},
};

// news.google.com currently chains WE2 to GTS Root R4 (verified 2026-08-25).
constexpr char kGtsRootR4[] PROGMEM = R"CERT(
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

enum class BodyStatus { Ok, Timeout, TooLarge, Incomplete, NoMemory };

struct BodyResult {
  BodyStatus status = BodyStatus::Ok;
  String body;
  bool sourceItemsTruncated = false;
};

BodyResult readBoundedBody(HTTPClient& http) {
  BodyResult result;
  const int expected = http.getSize();
  StreamString decoded;
  if (!decoded.reserve(kMaximumBodyBytes)) {
    result.status = BodyStatus::NoMemory;
    return result;
  }

  WiFiClient* stream = http.getStreamPtr();
  if (stream == nullptr) {
    result.status = BodyStatus::Incomplete;
    return result;
  }
  const uint32_t deadline = millis() + kRequestTimeoutMs;
  char buffer[256];
  size_t received = 0;
  size_t itemCount = 0;
  size_t scanOffset = 0;
  while ((expected < 0 || received < static_cast<size_t>(expected)) &&
         (stream->connected() || stream->available() > 0)) {
    if (static_cast<int32_t>(deadline - millis()) <= 0) {
      result.status = BodyStatus::Timeout;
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
    received += static_cast<size_t>(count);
    if (received > kMaximumBodyBytes) {
      result.status = BodyStatus::TooLarge;
      return result;
    }
    if (!decoded.concat(buffer, static_cast<unsigned int>(count))) {
      result.status = BodyStatus::NoMemory;
      return result;
    }
    while (itemCount < kMaximumItemsPerFeed) {
      const int itemEnd = decoded.indexOf("</item>", scanOffset);
      if (itemEnd < 0) break;
      scanOffset = static_cast<size_t>(itemEnd) + 7;
      ++itemCount;
    }
    if (itemCount == kMaximumItemsPerFeed) {
      decoded.remove(scanOffset);
      result.sourceItemsTruncated = true;
      break;
    }
  }
  result.body = std::move(decoded);
  if (result.body.isEmpty() ||
      (!result.sourceItemsTruncated && result.body.indexOf("</rss>") < 0)) {
    result.status = BodyStatus::Incomplete;
  }
  return result;
}

SourceErrorKind classifyHttp(int status) {
  if (status == HTTP_CODE_REQUEST_TIMEOUT ||
      status == HTTP_CODE_TOO_MANY_REQUESTS || status >= 500) {
    return SourceErrorKind::Transient;
  }
  if (status == HTTP_CODE_UNAUTHORIZED || status == HTTP_CODE_FORBIDDEN) {
    return SourceErrorKind::Authentication;
  }
  return SourceErrorKind::NonRetryable;
}

struct FeedResult {
  bool succeeded = false;
  bool truncated = false;
  SourceErrorKind errorKind = SourceErrorKind::None;
  String error;
  std::vector<daybrief_core::ParsedNewsHeadline> headlines;
};

FeedResult fetchFeed(const FeedSpec& feed) {
  FeedResult result;
  WiFiClientSecure tls;
  tls.setCACert(kGtsRootR4);
  tls.setHandshakeTimeout(kRequestTimeoutMs / 1000);
  HTTPClient http;
  http.useHTTP10(true);
  http.setConnectTimeout(kRequestTimeoutMs);
  http.setTimeout(kRequestTimeoutMs);
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http.setRedirectLimit(3);
  if (!http.begin(tls, feed.url)) {
    result.errorKind = SourceErrorKind::Transient;
    result.error = "Google 뉴스 HTTPS 연결을 시작하지 못했습니다.";
    return result;
  }
  http.addHeader("Accept", "application/rss+xml, application/xml");
  http.addHeader("Accept-Encoding", "identity");
  http.addHeader("User-Agent", "M5Paper-DayBrief/1.0");
  const int status = http.GET();
  if (status < 0) {
    http.end();
    result.errorKind = SourceErrorKind::Transient;
    result.error = "Google 뉴스 전송 오류: " + HTTPClient::errorToString(status);
    return result;
  }
  if (status != HTTP_CODE_OK) {
    http.end();
    result.errorKind = classifyHttp(status);
    result.error = "Google 뉴스 HTTP 오류 (" + String(status) + ")";
    return result;
  }
  BodyResult response = readBoundedBody(http);
  http.end();
  if (response.status != BodyStatus::Ok) {
    result.errorKind = response.status == BodyStatus::TooLarge
                           ? SourceErrorKind::NonRetryable
                           : SourceErrorKind::Transient;
    result.error = response.status == BodyStatus::TooLarge
                       ? "Google 뉴스 후보 응답이 128KiB 제한을 초과했습니다."
                       : "Google 뉴스 응답을 제한 시간과 메모리 안에서 받지 못했습니다.";
    return result;
  }

  daybrief_core::NewsParseResult parsed = daybrief_core::parseGoogleNewsRss(
      std::string_view(response.body.c_str(), response.body.length()),
      feed.kind, kMaximumItemsPerFeed);
  if (!parsed.validFeed) {
    result.errorKind = SourceErrorKind::NonRetryable;
    result.error = "Google 뉴스 RSS 형식이 올바르지 않습니다.";
    return result;
  }
  result.succeeded = true;
  result.truncated =
      response.sourceItemsTruncated || parsed.sourceItemsTruncated;
  result.headlines = std::move(parsed.headlines);
  return result;
}

}  // namespace

NewsFetchResult GoogleNewsClient::fetchLatest(time_t now) {
  NewsFetchResult result;
  result.metadata.sourceName = "Google 뉴스 RSS";
  result.metadata.fetchedAt = now;
  result.headlines.reserve(NewsFetchResult::kMaximumHeadlines);
  if (now <= 0) {
    result.errorKind = SourceErrorKind::NonRetryable;
    result.error = "뉴스 수집 시각이 올바르지 않습니다.";
    return result;
  }

  std::vector<daybrief_core::ParsedNewsHeadline> candidates;
  candidates.reserve(kMaximumCandidates);
  size_t successfulFeeds = 0;
  bool transientFeedFailure = false;
  SourceErrorKind failureKind = SourceErrorKind::None;
  String failureMessage;
  for (const FeedSpec& feed : kFeeds) {
    FeedResult feedResult = fetchFeed(feed);
    if (!feedResult.succeeded) {
      Serial.printf("Google News %s failed: %s\n", feed.name,
                    feedResult.error.c_str());
      transientFeedFailure = transientFeedFailure ||
                             feedResult.errorKind == SourceErrorKind::Transient;
      if (failureKind == SourceErrorKind::None ||
          feedResult.errorKind == SourceErrorKind::Transient) {
        failureKind = feedResult.errorKind;
        failureMessage = feedResult.error;
      }
      continue;
    }
    ++successfulFeeds;
    result.sourceItemsTruncated =
        result.sourceItemsTruncated || feedResult.truncated;
    if (feedResult.headlines.size() > kCandidatesPerFeed) {
      feedResult.headlines.resize(kCandidatesPerFeed);
    }
    candidates.insert(candidates.end(),
                      std::make_move_iterator(feedResult.headlines.begin()),
                      std::make_move_iterator(feedResult.headlines.end()));
  }
  if (successfulFeeds == 0) {
    result.errorKind = failureKind == SourceErrorKind::None
                           ? SourceErrorKind::Transient
                           : failureKind;
    result.error = failureMessage.isEmpty()
                       ? "Google 뉴스 피드를 가져오지 못했습니다."
                       : failureMessage;
    return result;
  }
  result.partialTransientFailure = transientFeedFailure;

  const size_t candidateCount = candidates.size();
  std::vector<daybrief_core::ParsedNewsHeadline> selected =
      daybrief_core::selectMajorNews(
          std::move(candidates), static_cast<int64_t>(now),
          kMaximumCandidates, NewsFetchResult::kMaximumHeadlines);
  Serial.printf("Google News: feeds=%u candidates=%u selected=%u\n",
                static_cast<unsigned>(successfulFeeds),
                static_cast<unsigned>(candidateCount),
                static_cast<unsigned>(selected.size()));
  for (const daybrief_core::ParsedNewsHeadline& parsedHeadline :
       selected) {
    NewsHeadline headline;
    headline.title = String(parsedHeadline.title.c_str());
    headline.source = String(parsedHeadline.source.c_str());
    headline.guid = String(parsedHeadline.guid.c_str());
    headline.publishedAt = static_cast<time_t>(parsedHeadline.publishedEpoch);
    if (static_cast<int64_t>(headline.publishedAt) !=
        parsedHeadline.publishedEpoch) {
      continue;
    }
    result.headlines.push_back(std::move(headline));
  }
  result.metadata.available = !result.headlines.empty();
  return result;
}
