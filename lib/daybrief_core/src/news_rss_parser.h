#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace daybrief_core {

enum class NewsFeedKind : uint8_t {
  TopStories,
  Nation,
  World,
  Business,
};

struct ParsedNewsHeadline {
  std::string title;
  std::string source;
  std::string guid;
  int64_t publishedEpoch = 0;
  NewsFeedKind feedKind = NewsFeedKind::TopStories;
  size_t feedPosition = 0;
  uint8_t feedMask = 0;
  uint8_t feedAppearances = 1;
};

struct NewsParseResult {
  bool validFeed = false;
  bool sourceItemsTruncated = false;
  size_t sourceItemCount = 0;
  std::vector<ParsedNewsHeadline> headlines;
};

bool parseRfc1123Gmt(std::string_view text, int64_t& epoch);
bool kstDayKey(int64_t epoch, int32_t& dayKey);
std::string decodeXmlEntities(std::string_view text);
NewsParseResult parseGoogleNewsRss(std::string_view xml,
                                    NewsFeedKind feedKind,
                                    size_t maximumItems = 40);
std::vector<ParsedNewsHeadline> selectMajorNews(
    std::vector<ParsedNewsHeadline> candidates, int64_t nowEpoch,
    size_t maximumCandidates = 96, size_t maximumHeadlines = 6);
bool isNewsCacheFresh(int64_t nowEpoch, int64_t fetchedEpoch,
                      int64_t maximumAgeSeconds = 24 * 60 * 60);

}  // namespace daybrief_core
