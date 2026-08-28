#include "fortune_core.h"

#include <array>
#include <cstddef>

namespace daybrief_core {
namespace {

constexpr std::array<const char*, 12> kZodiacs = {
    "쥐띠", "소띠", "호랑이띠", "토끼띠", "용띠", "뱀띠",
    "말띠", "양띠", "원숭이띠", "닭띠", "개띠", "돼지띠"};

constexpr std::array<const char*, 12> kGeneral = {
    "작은 진전이 하루의 흐름을 단단하게 만듭니다.",
    "익숙한 일에서 새로운 실마리를 발견할 수 있습니다.",
    "차분히 순서를 지키면 기대한 결과에 가까워집니다.",
    "주변의 선의가 뜻밖의 도움으로 이어질 수 있습니다.",
    "미뤄 둔 일을 가볍게 시작하기 좋은 날입니다.",
    "분명한 기준을 세우면 선택이 한결 쉬워집니다.",
    "꾸준히 쌓은 노력이 눈에 보이는 모양을 갖춥니다.",
    "여유 있는 태도가 좋은 대화를 불러옵니다.",
    "새로운 제안보다 중요한 것은 현재의 균형입니다.",
    "집중할 한 가지를 정하면 만족도가 높아집니다.",
    "솔직하고 부드러운 표현이 관계를 편안하게 합니다.",
    "생활 리듬을 정돈하면 마음도 가벼워집니다."};

constexpr std::array<const char*, 12> kAdvice = {
    "서두르기보다 첫 단계를 정확히 확인해 보세요.",
    "짧은 휴식 뒤에 중요한 결정을 내려 보세요.",
    "약속과 시간을 한 번 더 점검해 보세요.",
    "혼자 판단하기 어려우면 믿을 만한 사람에게 물어보세요.",
    "완벽함보다 오늘 끝낼 수 있는 범위를 택해 보세요.",
    "감정이 앞설 때는 답하기 전 숨을 고르세요.",
    "오래 미룬 정리 하나를 마무리해 보세요.",
    "상대의 말을 끝까지 듣고 핵심을 확인해 보세요.",
    "지출 전 필요와 욕구를 잠시 구분해 보세요.",
    "몸의 피로 신호를 가볍게 넘기지 마세요.",
    "낯선 방법은 작은 규모로 먼저 시험해 보세요.",
    "성과를 재촉하지 말고 과정의 기록을 남겨 보세요."};

constexpr std::array<const char*, 12> kLucky = {
    "정리", "산책", "따뜻한 차", "파란색", "메모", "오전",
    "책상", "대화", "초록색", "음악", "물", "가벼운 스트레칭"};

uint32_t mix(uint32_t value) {
  value ^= value >> 16;
  value *= 0x7feb352dU;
  value ^= value >> 15;
  value *= 0x846ca68bU;
  return value ^ (value >> 16);
}

}  // namespace

int zodiacIndexForBirthYear(int birthYear) {
  int index = (birthYear - 4) % 12;
  if (index < 0) index += 12;
  return index;
}

GeneratedFortune generateFortune(int32_t dayKey, int birthYear) {
  const int zodiacIndex = zodiacIndexForBirthYear(birthYear);
  const uint32_t seed = mix(static_cast<uint32_t>(dayKey) ^
                            (static_cast<uint32_t>(zodiacIndex) *
                             0x9e3779b9U));
  GeneratedFortune result;
  result.zodiac = kZodiacs[zodiacIndex];
  result.general = kGeneral[seed % kGeneral.size()];
  result.advice = kAdvice[(seed >> 8) % kAdvice.size()];
  result.luckyKeyword = kLucky[(seed >> 16) % kLucky.size()];
  return result;
}

}  // namespace daybrief_core
