#include "fortune_service.h"

#include "app_config.h"
#include "fortune_core.h"

Fortune FortuneService::forDay(int32_t dayKey) const {
  const daybrief_core::GeneratedFortune generated =
      daybrief_core::generateFortune(dayKey, app_config::kBirthYear);
  Fortune result;
  result.dayKey = dayKey;
  result.zodiac = String(generated.zodiac.c_str());
  result.general = String(generated.general.c_str());
  result.advice = String(generated.advice.c_str());
  result.luckyKeyword = String(generated.luckyKeyword.c_str());
  return result;
}
