#pragma once

#include <string>
#include <string_view>

namespace calendar_core {

std::string normalizeEventLocation(std::string_view location);
std::string formatEventDetail(std::string_view title,
                              std::string_view location);

}  // namespace calendar_core
