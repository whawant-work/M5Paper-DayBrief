#include <unity.h>

#include <fstream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include "news_rss_parser.h"

using daybrief_core::NewsFeedKind;
using daybrief_core::NewsParseResult;
using daybrief_core::ParsedNewsHeadline;
using daybrief_core::decodeXmlEntities;
using daybrief_core::isNewsCacheFresh;
using daybrief_core::kstDayKey;
using daybrief_core::parseGoogleNewsRss;
using daybrief_core::parseRfc1123Gmt;
using daybrief_core::selectMajorNews;

namespace {

constexpr int64_t kNow = 1712019600;  // Tue, 02 Apr 2024 01:00:00 GMT

ParsedNewsHeadline headline(const char* title, const char* source,
                            const char* guid, int64_t published,
                            NewsFeedKind feed = NewsFeedKind::TopStories,
                            size_t position = 0) {
  ParsedNewsHeadline value;
  value.title = title;
  value.source = source;
  value.guid = guid;
  value.publishedEpoch = published;
  value.feedKind = feed;
  value.feedPosition = position;
  value.feedMask = static_cast<uint8_t>(1u << static_cast<uint8_t>(feed));
  return value;
}

}  // namespace

void test_parses_fixture_without_calendar_day_filter_and_deduplicates() {
  std::ifstream input("test/test_news_rss/google_news_fixture.xml");
  TEST_ASSERT_TRUE(input.good());
  const std::string xml((std::istreambuf_iterator<char>(input)),
                        std::istreambuf_iterator<char>());
  const NewsParseResult result =
      parseGoogleNewsRss(xml, NewsFeedKind::Nation);
  TEST_ASSERT_TRUE(result.validFeed);
  TEST_ASSERT_EQUAL_UINT32(3, result.headlines.size());
  TEST_ASSERT_EQUAL_STRING("경제 & 생활", result.headlines[0].title.c_str());
  TEST_ASSERT_EQUAL_STRING("연합뉴스", result.headlines[0].source.c_str());
  TEST_ASSERT_EQUAL_STRING("guid-a", result.headlines[0].guid.c_str());
  TEST_ASSERT_EQUAL_INT(static_cast<int>(NewsFeedKind::Nation),
                        static_cast<int>(result.headlines[0].feedKind));
  TEST_ASSERT_EQUAL_STRING("전날 기사",
                           result.headlines[2].title.c_str());
}

void test_parses_linebreakless_xml_and_cdata_independent_of_chunks() {
  const std::string xml =
      "<?xml version=\"1.0\"?><rss><channel><item><title><![CDATA[A &amp; "
      "B - Source]]></title><description>ignored</description><source "
      "url=\"x\">Source</source><pubDate>Mon, 01 Apr 2024 15:00:01 "
      "GMT</pubDate><guid isPermaLink=\"false\">one</guid></item></channel>"
      "</rss>";
  const NewsParseResult result =
      parseGoogleNewsRss(xml, NewsFeedKind::TopStories);
  TEST_ASSERT_TRUE(result.validFeed);
  TEST_ASSERT_EQUAL_UINT32(1, result.headlines.size());
  TEST_ASSERT_EQUAL_STRING("A & B", result.headlines[0].title.c_str());
}

void test_enforces_per_feed_item_limit() {
  std::string xml = "<rss><channel>";
  for (int i = 0; i < 41; ++i) {
    xml += "<item><title>Title " + std::to_string(i) +
           " - S</title><source>S</source><pubDate>Tue, 02 Apr 2024 "
           "00:00:00 GMT</pubDate><guid>g" +
           std::to_string(i) + "</guid></item>";
  }
  xml += "</channel></rss>";
  const NewsParseResult result =
      parseGoogleNewsRss(xml, NewsFeedKind::Business);
  TEST_ASSERT_TRUE(result.sourceItemsTruncated);
  TEST_ASSERT_EQUAL_UINT32(40, result.headlines.size());
}

void test_selects_hard_news_and_only_major_sports() {
  std::vector<ParsedNewsHeadline> candidates;
  candidates.push_back(headline("정부, 새 경제 대책 발표", "연합뉴스", "a",
                                kNow - 300));
  candidates.push_back(headline("인기 아이돌 컴백 화보 공개", "연합뉴스", "b",
                                kNow - 200));
  candidates.push_back(headline("프로야구 감독 선수 이적 논의", "KBS", "c",
                                kNow - 100));
  candidates.push_back(headline("월드컵 국가대표 결승 진출", "KBS", "d",
                                kNow - 400));
  candidates.push_back(headline("월드컵 국가대표 결승 진출", "스포츠신문", "e",
                                kNow - 400, NewsFeedKind::World));
  candidates.push_back(headline("올림픽 개막 준비 완료", "KBS", "f",
                                kNow - 500, NewsFeedKind::World));
  const auto selected = selectMajorNews(std::move(candidates), kNow);
  TEST_ASSERT_EQUAL_UINT32(2, selected.size());
  bool foundPolicy = false;
  bool foundWorldCup = false;
  for (const auto& item : selected) {
    foundPolicy = foundPolicy || item.title == "정부, 새 경제 대책 발표";
    foundWorldCup = foundWorldCup || item.title == "월드컵 국가대표 결승 진출";
  }
  TEST_ASSERT_TRUE(foundPolicy);
  TEST_ASSERT_TRUE(foundWorldCup);
}

void test_clickbait_is_rejected_but_major_disaster_is_kept() {
  std::vector<ParsedNewsHeadline> candidates;
  candidates.push_back(headline("충격 근황 공개", "연합뉴스", "a", kNow - 10));
  candidates.push_back(
      headline("대형 산불 현장 포착, 주민 대피령", "YTN", "b", kNow - 20));
  const auto selected = selectMajorNews(std::move(candidates), kNow);
  TEST_ASSERT_EQUAL_UINT32(1, selected.size());
  TEST_ASSERT_EQUAL_STRING("대형 산불 현장 포착, 주민 대피령",
                           selected[0].title.c_str());
}

void test_cross_feed_duplicates_gain_priority_and_merge_metadata() {
  std::vector<ParsedNewsHeadline> candidates;
  candidates.push_back(headline("국회, 주요 법안 통과", "연합뉴스", "same",
                                kNow - 3600, NewsFeedKind::Nation, 8));
  candidates.push_back(headline("반도체 수출 증가", "한국경제", "economy",
                                kNow - 600, NewsFeedKind::Business, 0));
  candidates.push_back(headline("국회, 주요 법안 통과", "연합뉴스", "same",
                                kNow - 3600, NewsFeedKind::TopStories, 4));
  const auto selected = selectMajorNews(std::move(candidates), kNow);
  TEST_ASSERT_EQUAL_UINT32(2, selected.size());
  TEST_ASSERT_EQUAL_STRING("국회, 주요 법안 통과",
                           selected[0].title.c_str());
  TEST_ASSERT_EQUAL_UINT8(2, selected[0].feedAppearances);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(NewsFeedKind::TopStories),
                        static_cast<int>(selected[0].feedKind));
}

void test_limits_one_source_to_two_and_excludes_stale_or_future_items() {
  std::vector<ParsedNewsHeadline> candidates;
  candidates.push_back(headline("정부 정책 첫 번째", "연합뉴스", "a", kNow - 1));
  candidates.push_back(headline("정부 정책 두 번째", "연합뉴스", "b", kNow - 2));
  candidates.push_back(headline("정부 정책 세 번째", "연합뉴스", "c", kNow - 3));
  candidates.push_back(headline("법원 주요 판결", "KBS", "d", kNow - 4));
  candidates.push_back(headline("너무 오래된 기사", "MBC", "e",
                                kNow - 72 * 60 * 60 - 1));
  candidates.push_back(headline("미래 기사", "SBS", "f", kNow + 60 * 60 + 1));
  const auto selected = selectMajorNews(std::move(candidates), kNow);
  TEST_ASSERT_EQUAL_UINT32(3, selected.size());
  unsigned yonhapCount = 0;
  for (const auto& item : selected) {
    if (item.source == "연합뉴스") ++yonhapCount;
  }
  TEST_ASSERT_EQUAL_UINT(2, yonhapCount);
}

void test_news_cache_freshness_is_inclusive_and_rejects_future() {
  TEST_ASSERT_TRUE(isNewsCacheFresh(kNow, kNow));
  TEST_ASSERT_TRUE(isNewsCacheFresh(kNow, kNow - 24 * 60 * 60));
  TEST_ASSERT_FALSE(isNewsCacheFresh(kNow, kNow - 24 * 60 * 60 - 1));
  TEST_ASSERT_FALSE(isNewsCacheFresh(kNow, kNow + 1));
  TEST_ASSERT_FALSE(isNewsCacheFresh(0, kNow));
}

void test_rfc1123_and_kst_boundary_are_strict() {
  int64_t beforeBoundary = 0;
  int64_t atBoundary = 0;
  TEST_ASSERT_TRUE(
      parseRfc1123Gmt("Mon, 01 Apr 2024 14:59:59 GMT", beforeBoundary));
  TEST_ASSERT_TRUE(
      parseRfc1123Gmt("Mon, 01 Apr 2024 15:00:00 GMT", atBoundary));
  int32_t dayKey = 0;
  TEST_ASSERT_TRUE(kstDayKey(beforeBoundary, dayKey));
  TEST_ASSERT_EQUAL_INT32(20240401, dayKey);
  TEST_ASSERT_TRUE(kstDayKey(atBoundary, dayKey));
  TEST_ASSERT_EQUAL_INT32(20240402, dayKey);
  TEST_ASSERT_FALSE(
      parseRfc1123Gmt("Mon, 01 Apr 2024 15:00:00 KST", atBoundary));
}

void test_decodes_minimum_named_and_numeric_xml_entities() {
  const std::string decoded =
      decodeXmlEntities("&lt;&quot;&apos;&amp;&gt; &#65; &#x1F600;");
  TEST_ASSERT_EQUAL_STRING("<\"'&> A 😀", decoded.c_str());
}

void test_rejects_malformed_feed_and_skips_malformed_item() {
  TEST_ASSERT_FALSE(
      parseGoogleNewsRss("<html></html>", NewsFeedKind::TopStories).validFeed);
  const NewsParseResult result = parseGoogleNewsRss(
      "<rss><channel><item><title>x</title></item></channel></rss>",
      NewsFeedKind::TopStories);
  TEST_ASSERT_TRUE(result.validFeed);
  TEST_ASSERT_TRUE(result.headlines.empty());
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_parses_fixture_without_calendar_day_filter_and_deduplicates);
  RUN_TEST(test_parses_linebreakless_xml_and_cdata_independent_of_chunks);
  RUN_TEST(test_enforces_per_feed_item_limit);
  RUN_TEST(test_selects_hard_news_and_only_major_sports);
  RUN_TEST(test_clickbait_is_rejected_but_major_disaster_is_kept);
  RUN_TEST(test_cross_feed_duplicates_gain_priority_and_merge_metadata);
  RUN_TEST(test_limits_one_source_to_two_and_excludes_stale_or_future_items);
  RUN_TEST(test_news_cache_freshness_is_inclusive_and_rejects_future);
  RUN_TEST(test_rfc1123_and_kst_boundary_are_strict);
  RUN_TEST(test_decodes_minimum_named_and_numeric_xml_entities);
  RUN_TEST(test_rejects_malformed_feed_and_skips_malformed_item);
  return UNITY_END();
}
