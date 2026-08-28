#pragma once

#include <cstdint>

#include "daybrief_types.h"

class FortuneService {
 public:
  // Uses the BIRTH_YEAR setting from app_config.h.
  Fortune forDay(int32_t dayKey) const;
};
