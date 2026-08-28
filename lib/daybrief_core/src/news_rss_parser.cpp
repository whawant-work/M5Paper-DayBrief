#include "news_rss_parser.h"

#include <algorithm>
#include <cctype>
#include <initializer_list>
#include <limits>
#include <unordered_map>
#include <unordered_set>

namespace daybrief_core {
namespace {

constexpr int64_t kSecondsPerDay = 86400;

enum class NewsCategory : uint8_t {
  Politics,
  Economy,
  International,
  Society,
  Sports,
  Other,
  Count,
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

bool isLeap(int year) {
  return year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
}

unsigned daysInMonth(int year, unsigned month) {
  static constexpr unsigned kDays[] = {31, 28, 31, 30, 31, 30,
                                        31, 31, 30, 31, 30, 31};
  return month == 2 && isLeap(year) ? 29 : kDays[month - 1];
}

bool parseUnsigned(std::string_view text, int& value) {
  if (text.empty()) return false;
  value = 0;
  for (char c : text) {
    if (c < '0' || c > '9') return false;
    value = value * 10 + (c - '0');
  }
  return true;
}

int monthNumber(std::string_view month) {
  static constexpr const char* kMonths[] = {"Jan", "Feb", "Mar", "Apr",
                                             "May", "Jun", "Jul", "Aug",
                                             "Sep", "Oct", "Nov", "Dec"};
  for (int i = 0; i < 12; ++i) {
    if (month == kMonths[i]) return i + 1;
  }
  return 0;
}

std::string_view trim(std::string_view value) {
  while (!value.empty() &&
         std::isspace(static_cast<unsigned char>(value.front()))) {
    value.remove_prefix(1);
  }
  while (!value.empty() &&
         std::isspace(static_cast<unsigned char>(value.back()))) {
    value.remove_suffix(1);
  }
  return value;
}

std::string tagValue(std::string_view item, std::string_view tag,
                     bool allowAttributes = false) {
  const std::string opening = "<" + std::string(tag);
  size_t start = item.find(opening);
  if (start == std::string_view::npos) return {};
  const size_t nameEnd = start + opening.size();
  if (nameEnd >= item.size() ||
      (!allowAttributes && item[nameEnd] != '>') ||
      (allowAttributes && item[nameEnd] != '>' &&
       !std::isspace(static_cast<unsigned char>(item[nameEnd])))) {
    return {};
  }
  start = item.find('>', nameEnd);
  if (start == std::string_view::npos) return {};
  ++start;
  const std::string closing = "</" + std::string(tag) + ">";
  const size_t end = item.find(closing, start);
  if (end == std::string_view::npos) return {};
  std::string_view content = trim(item.substr(start, end - start));
  if (content.size() >= 12 && content.substr(0, 9) == "<![CDATA[" &&
      content.substr(content.size() - 3) == "]]>") {
    content.remove_prefix(9);
    content.remove_suffix(3);
  }
  return decodeXmlEntities(content);
}

void appendUtf8(uint32_t codePoint, std::string& output) {
  if (codePoint <= 0x7f) {
    output.push_back(static_cast<char>(codePoint));
  } else if (codePoint <= 0x7ff) {
    output.push_back(static_cast<char>(0xc0 | (codePoint >> 6)));
    output.push_back(static_cast<char>(0x80 | (codePoint & 0x3f)));
  } else if (codePoint <= 0xffff) {
    output.push_back(static_cast<char>(0xe0 | (codePoint >> 12)));
    output.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3f)));
    output.push_back(static_cast<char>(0x80 | (codePoint & 0x3f)));
  } else if (codePoint <= 0x10ffff) {
    output.push_back(static_cast<char>(0xf0 | (codePoint >> 18)));
    output.push_back(static_cast<char>(0x80 | ((codePoint >> 12) & 0x3f)));
    output.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3f)));
    output.push_back(static_cast<char>(0x80 | (codePoint & 0x3f)));
  }
}

std::string normalizedTitle(std::string_view title) {
  std::string result;
  result.reserve(title.size());
  bool pendingSpace = false;
  for (unsigned char c : title) {
    if (std::isspace(c)) {
      pendingSpace = !result.empty();
      continue;
    }
    if (pendingSpace) result.push_back(' ');
    pendingSpace = false;
    result.push_back(c < 128 ? static_cast<char>(std::tolower(c))
                             : static_cast<char>(c));
  }
  return result;
}

bool containsAny(std::string_view text,
                 std::initializer_list<std::string_view> terms) {
  for (std::string_view term : terms) {
    if (text.find(term) != std::string_view::npos) return true;
  }
  return false;
}

bool isGeneralNewsSource(std::string_view source) {
  return containsAny(
      source, {"연합뉴스", "뉴스1", "뉴시스", "KBS", "MBC", "SBS", "YTN",
               "JTBC", "한겨레", "경향신문", "조선일보", "중앙일보",
               "동아일보", "한국일보", "서울신문", "매일경제", "한국경제",
               "머니투데이", "전자신문"});
}

bool isHardEmergency(std::string_view title) {
  return containsAny(title, {"참사", "재난", "지진", "산불", "태풍", "폭우",
                             "홍수", "붕괴", "화재", "폭발", "테러", "전쟁",
                             "피습", "대피령"});
}

bool isMajorSports(std::string_view title) {
  if (containsAny(title, {"올림픽", "패럴림픽", "월드컵", "아시안게임",
                          "세계선수권"})) {
    return true;
  }
  const bool nationalTeam =
      containsAny(title, {"국가대표", "한국 대표", "대한민국 대표"});
  const bool majorResult =
      containsAny(title, {"결승", "우승", "메달", "금메달", "은메달", "동메달"});
  return nationalTeam && majorResult;
}

bool shouldExclude(const ParsedNewsHeadline& headline) {
  const std::string_view title = headline.title;
  const bool emergency = isHardEmergency(title);
  const bool entertainment = containsAny(
      title, {"연예", "예능", "아이돌", "걸그룹", "보이그룹", "드라마",
              "열애", "화보", "컴백", "팬미팅", "방송인", "유튜버",
              "인플루언서", "연예대상", "배우 ", "배우·", "가수 "});
  if (entertainment && !emergency) return true;

  const bool majorSports = isMajorSports(title);
  const bool sports = majorSports || containsAny(
      title, {"스포츠", "축구", "야구", "농구", "배구", "골프", "테니스",
              "선수", "감독", "리그", "홈런", "이적", "부상"});
  if (sports) {
    const uint8_t topMask =
        static_cast<uint8_t>(1u << static_cast<uint8_t>(NewsFeedKind::TopStories));
    if (!majorSports || (headline.feedMask & topMask) == 0 ||
        !isGeneralNewsSource(headline.source)) {
      return true;
    }
  }

  const bool clickbait = containsAny(
      title, {"충격", "역대급", "정체는", "근황", "포착", "무슨 일",
              "이유는", "알고보니", "알고 보니", "깜짝", "대반전", "소름"});
  return clickbait && !emergency;
}

NewsCategory classifyCategory(const ParsedNewsHeadline& headline) {
  const std::string_view title = headline.title;
  if (isMajorSports(title)) return NewsCategory::Sports;
  if (containsAny(title, {"대통령", "국회", "정부", "장관", "정당", "선거",
                          "법안", "외교", "북한"})) {
    return NewsCategory::Politics;
  }
  if (headline.feedKind == NewsFeedKind::Business ||
      containsAny(title, {"경제", "금리", "증시", "주가", "환율", "수출",
                          "기업", "부동산", "물가", "반도체"})) {
    return NewsCategory::Economy;
  }
  if (headline.feedKind == NewsFeedKind::World ||
      containsAny(title, {"미국", "중국", "일본", "유럽", "러시아", "우크라이나",
                          "이스라엘", "가자", "해외"})) {
    return NewsCategory::International;
  }
  if (headline.feedKind == NewsFeedKind::Nation || isHardEmergency(title) ||
      containsAny(title, {"법원", "검찰", "경찰", "사고", "교육", "의료",
                          "노동", "기후"})) {
    return NewsCategory::Society;
  }
  return NewsCategory::Other;
}

int feedScore(NewsFeedKind kind) {
  switch (kind) {
    case NewsFeedKind::TopStories:
      return 100;
    case NewsFeedKind::Nation:
      return 72;
    case NewsFeedKind::World:
      return 68;
    case NewsFeedKind::Business:
      return 66;
  }
  return 0;
}

int candidateScore(const ParsedNewsHeadline& headline, int64_t nowEpoch) {
  int score = feedScore(headline.feedKind);
  score += static_cast<int>(headline.feedAppearances - 1) * 45;
  score += std::max(0, 40 - static_cast<int>(headline.feedPosition));
  if (isGeneralNewsSource(headline.source)) score += 12;
  const int64_t age = std::max<int64_t>(0, nowEpoch - headline.publishedEpoch);
  if (age <= 6 * 60 * 60) score += 30;
  else if (age <= 12 * 60 * 60) score += 20;
  else if (age <= 24 * 60 * 60) score += 10;
  else if (age > 48 * 60 * 60) score -= 25;
  return score;
}

}  // namespace

bool parseRfc1123Gmt(std::string_view text, int64_t& epoch) {
  // Google News currently emits "Tue, 25 Aug 2026 01:23:45 GMT".
  if (text.size() != 29 || text[3] != ',' || text[4] != ' ' ||
      text[7] != ' ' || text[11] != ' ' || text[16] != ' ' ||
      text[19] != ':' || text[22] != ':' || text[25] != ' ' ||
      text.substr(26) != "GMT") {
    return false;
  }
  int day, year, hour, minute, second;
  const int month = monthNumber(text.substr(8, 3));
  if (!parseUnsigned(text.substr(5, 2), day) ||
      !parseUnsigned(text.substr(12, 4), year) ||
      !parseUnsigned(text.substr(17, 2), hour) ||
      !parseUnsigned(text.substr(20, 2), minute) ||
      !parseUnsigned(text.substr(23, 2), second) || month == 0 || year < 1 ||
      day < 1 || static_cast<unsigned>(day) > daysInMonth(year, month) ||
      hour > 23 || minute > 59 || second > 59) {
    return false;
  }
  epoch = daysFromCivil(year, static_cast<unsigned>(month),
                        static_cast<unsigned>(day)) *
              kSecondsPerDay +
          hour * 3600 + minute * 60 + second;
  return true;
}

bool kstDayKey(int64_t epoch, int32_t& dayKey) {
  if (epoch > std::numeric_limits<int64_t>::max() - 9 * 3600) return false;
  const int64_t localEpoch = epoch + 9 * 3600;
  int64_t days = localEpoch / kSecondsPerDay;
  if (localEpoch % kSecondsPerDay < 0) --days;
  int year;
  unsigned month, day;
  civilFromDays(days, year, month, day);
  if (year < 1 || year > 9999) return false;
  dayKey = static_cast<int32_t>(year * 10000 + month * 100 + day);
  return true;
}

std::string decodeXmlEntities(std::string_view text) {
  std::string output;
  output.reserve(text.size());
  for (size_t i = 0; i < text.size();) {
    if (text[i] != '&') {
      output.push_back(text[i++]);
      continue;
    }
    const size_t semicolon = text.find(';', i + 1);
    if (semicolon == std::string_view::npos || semicolon - i > 12) {
      output.push_back(text[i++]);
      continue;
    }
    const std::string_view entity = text.substr(i + 1, semicolon - i - 1);
    if (entity == "amp") output.push_back('&');
    else if (entity == "lt") output.push_back('<');
    else if (entity == "gt") output.push_back('>');
    else if (entity == "quot") output.push_back('"');
    else if (entity == "apos") output.push_back('\'');
    else if (!entity.empty() && entity[0] == '#') {
      const bool hexadecimal = entity.size() > 2 &&
                               (entity[1] == 'x' || entity[1] == 'X');
      const size_t firstDigit = hexadecimal ? 2 : 1;
      uint32_t codePoint = 0;
      bool valid = firstDigit < entity.size();
      for (size_t j = firstDigit; valid && j < entity.size(); ++j) {
        const char c = entity[j];
        int digit = -1;
        if (c >= '0' && c <= '9') digit = c - '0';
        else if (hexadecimal && c >= 'a' && c <= 'f') digit = c - 'a' + 10;
        else if (hexadecimal && c >= 'A' && c <= 'F') digit = c - 'A' + 10;
        else valid = false;
        if (valid) codePoint = codePoint * (hexadecimal ? 16 : 10) + digit;
      }
      if (valid && codePoint != 0 && codePoint <= 0x10ffff &&
          !(codePoint >= 0xd800 && codePoint <= 0xdfff)) {
        appendUtf8(codePoint, output);
      } else {
        output.append(text.substr(i, semicolon - i + 1));
      }
    } else {
      output.append(text.substr(i, semicolon - i + 1));
    }
    i = semicolon + 1;
  }
  return output;
}

NewsParseResult parseGoogleNewsRss(std::string_view xml,
                                   NewsFeedKind feedKind,
                                   size_t maximumItems) {
  NewsParseResult result;
  result.headlines.reserve(maximumItems);
  result.validFeed = xml.find("<rss") != std::string_view::npos &&
                      xml.find("<channel") != std::string_view::npos;
  if (!result.validFeed || maximumItems == 0) {
    return result;
  }

  std::unordered_set<std::string> seenGuids;
  std::unordered_set<std::string> seenTitles;
  size_t position = 0;
  while (true) {
    const size_t itemStart = xml.find("<item", position);
    if (itemStart == std::string_view::npos) break;
    const size_t openingEnd = xml.find('>', itemStart + 5);
    if (openingEnd == std::string_view::npos) {
      result.validFeed = false;
      break;
    }
    const size_t itemEnd = xml.find("</item>", openingEnd + 1);
    if (itemEnd == std::string_view::npos) {
      result.validFeed = false;
      break;
    }
    position = itemEnd + 7;
    ++result.sourceItemCount;
    if (result.sourceItemCount > maximumItems) {
      result.sourceItemsTruncated = true;
      break;
    }

    const std::string_view item =
        xml.substr(openingEnd + 1, itemEnd - openingEnd - 1);
    std::string title = tagValue(item, "title");
    std::string source = tagValue(item, "source", true);
    std::string guid = tagValue(item, "guid", true);
    const std::string published = tagValue(item, "pubDate");
    int64_t publishedEpoch;
    if (title.empty() || title.size() > 512 || source.size() > 128 ||
        guid.size() > 1024 || published.empty() ||
        !parseRfc1123Gmt(published, publishedEpoch)) {
      continue;
    }

    const std::string suffix = " - " + source;
    if (!source.empty() && title.size() > suffix.size() &&
        title.compare(title.size() - suffix.size(), suffix.size(), suffix) ==
            0) {
      title.erase(title.size() - suffix.size());
    }
    const std::string normalized = normalizedTitle(title);
    if (normalized.empty() ||
        (!guid.empty() && seenGuids.find(guid) != seenGuids.end()) ||
        seenTitles.find(normalized) != seenTitles.end()) {
      continue;
    }
    if (!guid.empty()) seenGuids.insert(guid);
    seenTitles.insert(normalized);
    ParsedNewsHeadline headline;
    headline.title = std::move(title);
    headline.source = std::move(source);
    headline.guid = std::move(guid);
    headline.publishedEpoch = publishedEpoch;
    headline.feedKind = feedKind;
    headline.feedPosition = result.sourceItemCount - 1;
    headline.feedMask =
        static_cast<uint8_t>(1u << static_cast<uint8_t>(feedKind));
    result.headlines.push_back(std::move(headline));
  }
  return result;
}

std::vector<ParsedNewsHeadline> selectMajorNews(
    std::vector<ParsedNewsHeadline> candidates, int64_t nowEpoch,
    size_t maximumCandidates, size_t maximumHeadlines) {
  if (maximumCandidates == 0 || maximumHeadlines == 0 || nowEpoch <= 0) {
    return {};
  }

  // Interleave equal feed positions before applying the global bound so one
  // long feed cannot consume the entire candidate budget.
  std::stable_sort(candidates.begin(), candidates.end(),
                   [](const ParsedNewsHeadline& left,
                      const ParsedNewsHeadline& right) {
                     if (left.feedPosition != right.feedPosition) {
                       return left.feedPosition < right.feedPosition;
                     }
                     return static_cast<uint8_t>(left.feedKind) <
                            static_cast<uint8_t>(right.feedKind);
                   });
  if (candidates.size() > maximumCandidates) {
    candidates.resize(maximumCandidates);
  }

  std::vector<ParsedNewsHeadline> merged;
  merged.reserve(candidates.size());
  std::vector<std::string> normalized;
  normalized.reserve(candidates.size());
  for (ParsedNewsHeadline& candidate : candidates) {
    if (candidate.publishedEpoch > nowEpoch + 60 * 60 ||
        nowEpoch - candidate.publishedEpoch > 72 * 60 * 60) {
      continue;
    }
    const std::string titleKey = normalizedTitle(candidate.title);
    if (titleKey.empty()) continue;
    size_t duplicate = merged.size();
    for (size_t i = 0; i < merged.size(); ++i) {
      if ((!candidate.guid.empty() && candidate.guid == merged[i].guid) ||
          titleKey == normalized[i]) {
        duplicate = i;
        break;
      }
    }
    if (duplicate != merged.size()) {
      ParsedNewsHeadline& existing = merged[duplicate];
      existing.feedMask |= candidate.feedMask;
      if (existing.feedAppearances < std::numeric_limits<uint8_t>::max()) {
        ++existing.feedAppearances;
      }
      if (feedScore(candidate.feedKind) > feedScore(existing.feedKind) ||
          (candidate.feedKind == existing.feedKind &&
           candidate.feedPosition < existing.feedPosition)) {
        existing.feedKind = candidate.feedKind;
        existing.feedPosition = candidate.feedPosition;
      }
      continue;
    }
    merged.push_back(std::move(candidate));
    normalized.push_back(std::move(titleKey));
  }

  struct RankedCandidate {
    ParsedNewsHeadline headline;
    NewsCategory category;
    int score;
    bool selected = false;
  };
  std::vector<RankedCandidate> ranked;
  ranked.reserve(merged.size());
  for (ParsedNewsHeadline& headline : merged) {
    if (shouldExclude(headline)) continue;
    const NewsCategory category = classifyCategory(headline);
    const int score = candidateScore(headline, nowEpoch);
    ranked.push_back({std::move(headline), category, score});
  }

  std::unordered_map<std::string, size_t> sourceCounts;
  size_t categoryCounts[static_cast<size_t>(NewsCategory::Count)]{};
  std::vector<ParsedNewsHeadline> selected;
  selected.reserve(std::min(maximumHeadlines, ranked.size()));
  while (selected.size() < maximumHeadlines) {
    size_t best = ranked.size();
    int bestScore = std::numeric_limits<int>::min();
    for (size_t i = 0; i < ranked.size(); ++i) {
      RankedCandidate& candidate = ranked[i];
      if (candidate.selected ||
          sourceCounts[candidate.headline.source] >= 2) {
        continue;
      }
      const size_t category = static_cast<size_t>(candidate.category);
      const int adjusted =
          candidate.score - static_cast<int>(categoryCounts[category]) * 24;
      if (best == ranked.size() || adjusted > bestScore) {
        best = i;
        bestScore = adjusted;
      }
    }
    if (best == ranked.size()) break;
    RankedCandidate& chosen = ranked[best];
    chosen.selected = true;
    ++sourceCounts[chosen.headline.source];
    ++categoryCounts[static_cast<size_t>(chosen.category)];
    selected.push_back(std::move(chosen.headline));
  }
  return selected;
}

bool isNewsCacheFresh(int64_t nowEpoch, int64_t fetchedEpoch,
                      int64_t maximumAgeSeconds) {
  return nowEpoch > 0 && fetchedEpoch > 0 && maximumAgeSeconds >= 0 &&
         fetchedEpoch <= nowEpoch && nowEpoch - fetchedEpoch <= maximumAgeSeconds;
}

}  // namespace daybrief_core
