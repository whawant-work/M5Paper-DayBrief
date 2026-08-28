#pragma once

#include <cstdint>
#include <string>

namespace daybrief_core {

struct GeneratedFortune {
  std::string zodiac;
  std::string general;
  std::string advice;
  std::string luckyKeyword;
};

int zodiacIndexForBirthYear(int birthYear);
GeneratedFortune generateFortune(int32_t dayKey, int birthYear);

}  // namespace daybrief_core
