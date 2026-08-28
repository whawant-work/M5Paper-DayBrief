#include "event_text.h"

#include <cctype>

namespace calendar_core {
namespace {

bool isInlineWhitespace(char value) {
  return value == ' ' || value == '\t' || value == '\r' || value == '\n' ||
         value == '\f' || value == '\v';
}

std::string normalizeInlineText(std::string_view text) {
  std::string result;
  result.reserve(text.size());
  bool pendingSpace = false;
  for (char value : text) {
    if (isInlineWhitespace(value)) {
      pendingSpace = !result.empty();
      continue;
    }
    if (pendingSpace) result.push_back(' ');
    result.push_back(value);
    pendingSpace = false;
  }
  return result;
}

bool startsWithCaseInsensitive(std::string_view value,
                               std::string_view prefix) {
  if (value.size() < prefix.size()) return false;
  for (size_t index = 0; index < prefix.size(); ++index) {
    const auto left = static_cast<unsigned char>(value[index]);
    const auto right = static_cast<unsigned char>(prefix[index]);
    if (std::tolower(left) != std::tolower(right)) return false;
  }
  return true;
}

bool isUrl(std::string_view value) {
  return startsWithCaseInsensitive(value, "http://") ||
         startsWithCaseInsensitive(value, "https://") ||
         startsWithCaseInsensitive(value, "www.");
}

}  // namespace

std::string normalizeEventLocation(std::string_view location) {
  std::string normalized = normalizeInlineText(location);
  if (isUrl(normalized)) return {};
  return normalized;
}

std::string formatEventDetail(std::string_view title,
                              std::string_view location) {
  std::string result = normalizeInlineText(title);
  const std::string normalizedLocation = normalizeEventLocation(location);
  if (!normalizedLocation.empty()) {
    result += "  [";
    result += normalizedLocation;
    result += ']';
  }
  return result;
}

}  // namespace calendar_core
