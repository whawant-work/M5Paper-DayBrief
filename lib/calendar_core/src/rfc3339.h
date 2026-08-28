#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace calendar_core {

bool parseRfc3339(std::string_view value, int64_t& epoch);
std::string formatUtcRfc3339(int64_t epoch);

}  // namespace calendar_core
