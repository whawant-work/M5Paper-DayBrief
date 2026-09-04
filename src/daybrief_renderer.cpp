#include "daybrief_renderer.h"

#include <algorithm>
#include <vector>

#include "event_text.h"

namespace {

constexpr int kWidth = 540;
constexpr int kHeight = 960;
constexpr int kPageLeft = 14;
constexpr int kPageRight = kWidth - 14;
constexpr int kHeaderBottom = 108;
constexpr int kWeatherTop = kHeaderBottom;
constexpr int kCalendarTop = 235;
constexpr int kNewsTop = 507;
constexpr int kFortuneTop = 808;
constexpr int kContentBottom = 952;
constexpr int kBatteryX = 300;
constexpr int kBatteryY = 4;
constexpr int kBatteryWidth = kWidth - kBatteryX - 12;
constexpr int kBatteryHeight = 90;
constexpr int kHeaderLeftWidth = kBatteryX - 12;
constexpr int kHeaderPartialHeight = 94;
constexpr int kMaximumEvents = 9;
constexpr int kMaximumHeadlines = 6;
constexpr const char* kWeekdays[] = {"일", "월", "화", "수",
                                      "목", "금", "토"};

size_t utf8CodepointLength(const String& text, size_t offset) {
  const uint8_t lead = static_cast<uint8_t>(text[offset]);
  size_t expected = 1;
  if ((lead & 0xE0) == 0xC0) {
    expected = 2;
  } else if ((lead & 0xF0) == 0xE0) {
    expected = 3;
  } else if ((lead & 0xF8) == 0xF0) {
    expected = 4;
  } else if ((lead & 0x80) != 0) {
    return 1;
  }
  if (offset + expected > text.length()) return 1;
  for (size_t i = 1; i < expected; ++i) {
    if ((static_cast<uint8_t>(text[offset + i]) & 0xC0) != 0x80) return 1;
  }
  return expected;
}

String fitText(M5Canvas& canvas, const String& text, int maxWidth) {
  if (maxWidth <= 0) return "";
  String normalized = text;
  normalized.replace("\r", " ");
  normalized.replace("\n", " ");
  if (canvas.textWidth(normalized) <= maxWidth) return normalized;

  const String ellipsis = "...";
  if (canvas.textWidth(ellipsis) > maxWidth) return "";
  String fitted;
  size_t offset = 0;
  while (offset < normalized.length()) {
    const size_t length = utf8CodepointLength(normalized, offset);
    const String candidate =
        fitted + normalized.substring(offset, offset + length) + ellipsis;
    if (canvas.textWidth(candidate) > maxWidth) break;
    fitted += normalized.substring(offset, offset + length);
    offset += length;
  }
  return fitted + ellipsis;
}

String formatDate(const tm& localDate) {
  const int weekday = std::max(0, std::min(localDate.tm_wday, 6));
  char buffer[64];
  snprintf(buffer, sizeof(buffer), "%d. %d. %d. (%s)",
           localDate.tm_year + 1900, localDate.tm_mon + 1, localDate.tm_mday,
           kWeekdays[weekday]);
  return String(buffer);
}

String formatEventTime(const CalendarEvent& event) {
  if (event.allDay) return "종일";
  if (!event.timeKnown) return "--:--";
  const int minute = std::max(0, std::min(event.startMinute, 24 * 60 - 1));
  char buffer[8];
  snprintf(buffer, sizeof(buffer), "%02d:%02d", minute / 60, minute % 60);
  return String(buffer);
}

String formatCollectedAt(time_t value) {
  if (value <= 0) return "";
  tm local{};
  if (localtime_r(&value, &local) == nullptr) return "";
  char buffer[20];
  if (strftime(buffer, sizeof(buffer), "%Y.%m.%d %H:%M", &local) == 0) {
    return "";
  }
  return String(buffer);
}

String temperatureText(bool available, int value) {
  return available ? String(value) + "°C" : "--°C";
}

String sourceFailureText(const char* source, const String& error) {
  String text = String(source) + " 정보를 불러오지 못했습니다.";
  if (!error.isEmpty()) text += "  " + error;
  return text;
}

void drawSun(M5Canvas& canvas, int centerX, int centerY, int radius) {
  const int rayInner = radius + 5;
  const int rayOuter = radius + 10;
  canvas.fillCircle(centerX, centerY, radius, TFT_LIGHTGRAY);
  canvas.drawCircle(centerX, centerY, radius, TFT_BLACK);
  canvas.drawCircle(centerX, centerY, radius - 1, TFT_BLACK);
  canvas.fillRect(centerX - 1, centerY - rayOuter, 3,
                  rayOuter - rayInner + 1, TFT_BLACK);
  canvas.fillRect(centerX - 1, centerY + rayInner, 3,
                  rayOuter - rayInner + 1, TFT_BLACK);
  canvas.fillRect(centerX - rayOuter, centerY - 1,
                  rayOuter - rayInner + 1, 3, TFT_BLACK);
  canvas.fillRect(centerX + rayInner, centerY - 1,
                  rayOuter - rayInner + 1, 3, TFT_BLACK);
  constexpr float kDiagonal = 0.7071f;
  for (int xSign : {-1, 1}) {
    for (int ySign : {-1, 1}) {
      const int innerX = centerX +
                         static_cast<int>(xSign * rayInner * kDiagonal);
      const int innerY = centerY +
                         static_cast<int>(ySign * rayInner * kDiagonal);
      const int outerX = centerX +
                         static_cast<int>(xSign * rayOuter * kDiagonal);
      const int outerY = centerY +
                         static_cast<int>(ySign * rayOuter * kDiagonal);
      canvas.drawLine(innerX, innerY, outerX, outerY, TFT_BLACK);
      canvas.drawLine(innerX + 1, innerY, outerX + 1, outerY, TFT_BLACK);
    }
  }
}

void drawCloud(M5Canvas& canvas, int centerX, int centerY,
               uint32_t fillColor = TFT_SILVER) {
  canvas.fillRoundRect(centerX - 36, centerY - 1, 72, 20, 10, TFT_BLACK);
  canvas.fillCircle(centerX - 20, centerY, 11, TFT_BLACK);
  canvas.fillCircle(centerX, centerY - 8, 14, TFT_BLACK);
  canvas.fillCircle(centerX + 20, centerY, 11, TFT_BLACK);

  canvas.fillRoundRect(centerX - 33, centerY + 1, 66, 15, 8, fillColor);
  canvas.fillCircle(centerX - 20, centerY, 8, fillColor);
  canvas.fillCircle(centerX, centerY - 8, 11, fillColor);
  canvas.fillCircle(centerX + 20, centerY, 8, fillColor);
}

void drawSmallCloud(M5Canvas& canvas, int centerX, int centerY) {
  canvas.fillRoundRect(centerX - 24, centerY, 48, 15, 7, TFT_BLACK);
  canvas.fillCircle(centerX - 12, centerY, 8, TFT_BLACK);
  canvas.fillCircle(centerX + 3, centerY - 5, 10, TFT_BLACK);
  canvas.fillRoundRect(centerX - 21, centerY + 2, 42, 10, 5,
                       TFT_LIGHTGRAY);
  canvas.fillCircle(centerX - 12, centerY, 5, TFT_LIGHTGRAY);
  canvas.fillCircle(centerX + 3, centerY - 5, 7, TFT_LIGHTGRAY);
}

void drawRainStroke(M5Canvas& canvas, int x, int y) {
  canvas.drawLine(x, y, x - 4, y + 8, TFT_BLACK);
  canvas.drawLine(x + 1, y, x - 3, y + 8, TFT_BLACK);
}

void drawSnowflake(M5Canvas& canvas, int centerX, int centerY, int radius) {
  canvas.drawFastHLine(centerX - radius, centerY, radius * 2 + 1, TFT_BLACK);
  canvas.drawFastVLine(centerX, centerY - radius, radius * 2 + 1, TFT_BLACK);
  canvas.drawLine(centerX - radius + 1, centerY - radius + 1,
                  centerX + radius - 1, centerY + radius - 1, TFT_BLACK);
  canvas.drawLine(centerX - radius + 1, centerY + radius - 1,
                  centerX + radius - 1, centerY - radius + 1, TFT_BLACK);
}

void drawDrop(M5Canvas& canvas, int centerX, int top) {
  canvas.fillTriangle(centerX, top, centerX - 3, top + 6, centerX + 3,
                      top + 6, TFT_BLACK);
  canvas.fillCircle(centerX, top + 6, 3, TFT_BLACK);
  canvas.fillCircle(centerX, top + 5, 1, TFT_LIGHTGRAY);
}

void drawWeatherIcon(M5Canvas& canvas,
                     daybrief_core::WeatherCondition condition, int centerX,
                     int centerY) {
  using daybrief_core::WeatherCondition;
  switch (condition) {
    case WeatherCondition::Clear:
      drawSun(canvas, centerX, centerY, 15);
      return;
    case WeatherCondition::PartlyCloudy:
      drawSun(canvas, centerX - 23, centerY - 13, 9);
      drawCloud(canvas, centerX + 5, centerY, TFT_LIGHTGRAY);
      return;
    case WeatherCondition::Overcast:
      drawSmallCloud(canvas, centerX - 19, centerY - 12);
      drawCloud(canvas, centerX + 5, centerY, TFT_SILVER);
      return;
    case WeatherCondition::Shower:
      drawSun(canvas, centerX - 23, centerY - 14, 8);
      drawCloud(canvas, centerX + 5, centerY, TFT_SILVER);
      drawRainStroke(canvas, centerX - 18, centerY + 21);
      drawRainStroke(canvas, centerX + 4, centerY + 21);
      drawRainStroke(canvas, centerX + 26, centerY + 21);
      return;
    case WeatherCondition::Rain:
      drawCloud(canvas, centerX, centerY, TFT_SILVER);
      drawRainStroke(canvas, centerX - 22, centerY + 21);
      drawRainStroke(canvas, centerX, centerY + 21);
      drawRainStroke(canvas, centerX + 22, centerY + 21);
      return;
    case WeatherCondition::RainAndSnow:
      drawCloud(canvas, centerX, centerY, TFT_SILVER);
      drawRainStroke(canvas, centerX - 22, centerY + 21);
      drawSnowflake(canvas, centerX, centerY + 26, 4);
      drawRainStroke(canvas, centerX + 24, centerY + 21);
      return;
    case WeatherCondition::Snow:
      drawCloud(canvas, centerX, centerY, TFT_LIGHTGRAY);
      drawSnowflake(canvas, centerX - 23, centerY + 26, 4);
      drawSnowflake(canvas, centerX, centerY + 26, 4);
      drawSnowflake(canvas, centerX + 23, centerY + 26, 4);
      return;
    case WeatherCondition::Raindrops:
      drawCloud(canvas, centerX, centerY, TFT_LIGHTGRAY);
      drawDrop(canvas, centerX - 15, centerY + 20);
      drawDrop(canvas, centerX + 17, centerY + 21);
      return;
    case WeatherCondition::RaindropsAndSnow:
      drawCloud(canvas, centerX, centerY, TFT_LIGHTGRAY);
      drawDrop(canvas, centerX - 21, centerY + 20);
      drawSnowflake(canvas, centerX + 2, centerY + 26, 4);
      drawSnowflake(canvas, centerX + 25, centerY + 23, 3);
      return;
    case WeatherCondition::SnowFlurry:
      drawCloud(canvas, centerX - 7, centerY - 2, TFT_LIGHTGRAY);
      drawSnowflake(canvas, centerX + 17, centerY + 23, 4);
      drawSnowflake(canvas, centerX + 34, centerY + 17, 3);
      canvas.drawFastHLine(centerX - 32, centerY + 24, 20, TFT_BLACK);
      canvas.drawFastHLine(centerX - 25, centerY + 29, 17, TFT_BLACK);
      return;
    case WeatherCondition::Unknown:
      canvas.fillCircle(centerX, centerY, 20, TFT_LIGHTGRAY);
      canvas.drawCircle(centerX, centerY, 20, TFT_BLACK);
      canvas.drawCircle(centerX, centerY, 19, TFT_BLACK);
      canvas.setFont(&fonts::efontKR_24_b);
      canvas.setTextDatum(textdatum_t::middle_center);
      canvas.drawString("?", centerX, centerY);
      return;
  }
}

void drawSectionRule(M5Canvas& canvas, int top, const char* title) {
  canvas.fillRect(kPageLeft, top, kPageRight - kPageLeft, 2, TFT_BLACK);
  canvas.setFont(&fonts::efontKR_16_b);
  canvas.setTextDatum(textdatum_t::top_left);
  canvas.drawString(title, kPageLeft + 2, top + 8);
}

}  // namespace

void DayBriefRenderer::begin() { display_.setRotation(0); }

bool DayBriefRenderer::hasExpectedDisplaySize() const {
  return display_.width() == kWidth && display_.height() == kHeight;
}

bool DayBriefRenderer::showBriefing(const CalendarFetchResult& calendar,
                                    const WeatherFetchResult& weather,
                                    const NewsFetchResult& news,
                                    const Fortune& fortune,
                                    const HeaderStatus& headerStatus,
                                    FullRefreshMode refreshMode) {
  if (!createFullCanvas()) {
    Serial.println("DayBrief canvas allocation failed.");
    return false;
  }

  canvas_.fillSprite(TFT_WHITE);
  drawHeader(headerStatus);
  drawWeather(weather);
  drawCalendar(calendar);
  drawNews(news);
  drawFortune(fortune);
  canvas_.fillRect(kPageLeft, kContentBottom, kPageRight - kPageLeft, 2,
                   TFT_BLACK);

  const bool updated = pushFullCanvasAndWait(refreshMode);
  canvas_.deleteSprite();
  return updated;
}

bool DayBriefRenderer::showError(const String& message,
                                 const HeaderStatus& headerStatus,
                                 FullRefreshMode refreshMode) {
  if (!createFullCanvas()) {
    Serial.println("DayBrief error canvas allocation failed.");
    return false;
  }

  canvas_.fillSprite(TFT_WHITE);
  drawHeader(headerStatus);
  canvas_.fillRect(kPageLeft, 150, kPageRight - kPageLeft, 3, TFT_BLACK);
  canvas_.setFont(&fonts::efontKR_24_b);
  canvas_.setTextDatum(textdatum_t::top_left);
  canvas_.drawString("브리핑을 표시하지 못했습니다", 24, 177);
  canvas_.drawFastHLine(24, 220, kWidth - 48, TFT_BLACK);
  canvas_.setFont(&fonts::efontKR_16);
  drawMessageLines(message, 24, 246, kWidth - 48, 30, 8);

  canvas_.setFont(&fonts::efontKR_14);
  canvas_.setTextDatum(textdatum_t::top_left);
  canvas_.drawString(
      fitText(canvas_, headerStatus.battery.interactionState ==
                               InteractionState::Active
                           ? "휠을 조작하면 즉시 다시 시도합니다."
                           : "휠을 클릭하면 조작 모드로 전환합니다.",
              kWidth - 48),
      24, 510);

  const bool updated = pushFullCanvasAndWait(refreshMode);
  canvas_.deleteSprite();
  return updated;
}

bool DayBriefRenderer::updateBatteryStatus(
    const BatteryStatus& batteryStatus, PartialRefreshMode refreshMode) {
  M5Canvas batteryCanvas(&display_);
  batteryCanvas.setColorDepth(1);
  if (batteryCanvas.createSprite(kBatteryWidth, kBatteryHeight) == nullptr) {
    Serial.println("DayBrief battery canvas allocation failed.");
    return false;
  }

  batteryCanvas.fillSprite(TFT_WHITE);
  batteryCanvas.setTextColor(TFT_BLACK, TFT_WHITE);
  drawBatteryBlock(batteryCanvas, kBatteryX, kBatteryY, batteryStatus);
  const bool updated = pushPartialCanvasAndWait(
      batteryCanvas, kBatteryX, kBatteryY, refreshMode);
  batteryCanvas.deleteSprite();
  return updated;
}

bool DayBriefRenderer::updateLoadingStatus(const tm* localDate) {
  M5Canvas loadingCanvas(&display_);
  loadingCanvas.setColorDepth(1);
  if (loadingCanvas.createSprite(kHeaderLeftWidth, kHeaderPartialHeight) ==
      nullptr) {
    Serial.println("DayBrief loading canvas allocation failed.");
    return false;
  }

  loadingCanvas.fillSprite(TFT_WHITE);
  loadingCanvas.setTextColor(TFT_BLACK, TFT_WHITE);
  loadingCanvas.setFont(&fonts::efontKR_24_b);
  loadingCanvas.setTextDatum(textdatum_t::top_left);
  const String dateText =
      localDate != nullptr ? formatDate(*localDate) : "날짜 확인 중";
  loadingCanvas.drawString(
      fitText(loadingCanvas, dateText, kHeaderLeftWidth - 32), 16, 10);

  loadingCanvas.fillRect(16, 58, kHeaderLeftWidth - 32, 31, TFT_BLACK);
  loadingCanvas.setFont(&fonts::efontKR_14_b);
  loadingCanvas.setTextColor(TFT_WHITE, TFT_BLACK);
  loadingCanvas.setTextDatum(textdatum_t::middle_center);
  loadingCanvas.drawString("브리핑 불러오는 중", kHeaderLeftWidth / 2, 73);
  const bool updated = pushPartialCanvasAndWait(
      loadingCanvas, 0, 0, PartialRefreshMode::Quality);
  loadingCanvas.deleteSprite();
  return updated;
}

bool DayBriefRenderer::updateHeaderStatus(
    const HeaderStatus& headerStatus) {
  M5Canvas headerCanvas(&display_);
  headerCanvas.setColorDepth(1);
  if (headerCanvas.createSprite(kHeaderLeftWidth, kHeaderPartialHeight) ==
      nullptr) {
    Serial.println("DayBrief header canvas allocation failed.");
    return false;
  }

  headerCanvas.fillSprite(TFT_WHITE);
  headerCanvas.setTextColor(TFT_BLACK, TFT_WHITE);
  drawHeaderLeft(headerCanvas, headerStatus);
  const bool updated = pushPartialCanvasAndWait(
      headerCanvas, 0, 0, PartialRefreshMode::Quality);
  headerCanvas.deleteSprite();
  return updated;
}

void DayBriefRenderer::drawHeaderLeft(M5Canvas& target,
                                      const HeaderStatus& headerStatus) {
  target.setTextColor(TFT_BLACK, TFT_WHITE);
  target.setFont(&fonts::efontKR_24_b);
  target.setTextDatum(textdatum_t::top_left);
  const String dateText = headerStatus.dateIsValid
                              ? formatDate(headerStatus.localDate)
                              : "날짜 확인 필요";
  target.drawString(fitText(target, dateText, kHeaderLeftWidth - 32), 16, 10);

  target.setFont(&fonts::efontKR_14_b);
  target.drawString(
      fitText(target, "브리핑 갱신 " + headerStatus.scheduleUpdatedAt,
              kHeaderLeftWidth - 32),
      16, 64);
}

void DayBriefRenderer::drawHeader(const HeaderStatus& headerStatus) {
  drawHeaderLeft(canvas_, headerStatus);
  drawBatteryBlock(canvas_, 0, 0, headerStatus.battery);
  canvas_.drawFastHLine(12, kHeaderBottom - 1, kWidth - 24, TFT_BLACK);
  canvas_.setTextDatum(textdatum_t::top_left);
}

void DayBriefRenderer::drawBatteryBlock(
    M5Canvas& target, int originX, int originY,
    const BatteryStatus& batteryStatus) {
  target.setTextColor(TFT_BLACK, TFT_WHITE);
  target.setFont(&fonts::efontKR_16_b);
  target.setTextDatum(textdatum_t::middle_right);
  const String statusText = batteryStatusText(batteryStatus);
  const int batteryRight = kWidth - 14 - originX;
  const int statusY = kBatteryY + 22 - originY;
  const int batteryLeft = batteryRight - target.textWidth(statusText);
  if (batteryStatus.interactionState == InteractionState::Active) {
    target.fillCircle(batteryLeft - 11, statusY, 7, TFT_BLACK);
  }
  target.drawString(statusText, batteryRight, statusY);

  target.setFont(&fonts::efontKR_14_b);
  target.drawString(
      fitText(target, "배터리 갱신 " + batteryStatus.updatedAt,
              kBatteryWidth - 8),
      batteryRight, kBatteryY + 64 - originY);
  target.setTextDatum(textdatum_t::top_left);
}

String DayBriefRenderer::batteryStatusText(
    const BatteryStatus& batteryStatus) const {
  String status =
      batteryStatus.level >= 0 ? String(batteryStatus.level) + "%" : "--%";
  status += " | ";
  status += batteryStatus.voltageMv > 0
                ? String(batteryStatus.voltageMv) + " mV"
                : "---- mV";
  return status;
}

void DayBriefRenderer::drawWeather(const WeatherFetchResult& weather) {
  drawSectionRule(canvas_, kWeatherTop, "날씨 · 19~21시");
  canvas_.setClipRect(kPageLeft, kWeatherTop + 2,
                      kPageRight - kPageLeft, kCalendarTop - kWeatherTop - 3);

  canvas_.setFont(&fonts::efontKR_14_b);
  canvas_.setTextDatum(textdatum_t::top_right);
  if (weather.ok() && weather.metadata.available) {
    String sourceLabel = weather.summary.locationName;
    if (weather.metadata.fromCache) sourceLabel += " · 저장됨";
    canvas_.drawString(fitText(canvas_, sourceLabel, 280),
                       kPageRight - 2, kWeatherTop + 11);
  }

  canvas_.setTextDatum(textdatum_t::top_left);
  if (!weather.ok()) {
    canvas_.setFont(&fonts::efontKR_16);
    drawMessageLines(sourceFailureText("날씨", weather.error),
                     kPageLeft + 2, kWeatherTop + 48,
                     kPageRight - kPageLeft - 8, 27, 2);
  } else if (!weather.metadata.available) {
    canvas_.setFont(&fonts::efontKR_16);
    canvas_.drawString("해당 날짜의 날씨 정보가 없습니다.", kPageLeft + 2,
                       kWeatherTop + 53);
  } else {
    canvas_.setFont(&fonts::efontKR_24_b);
    canvas_.drawString(fitText(canvas_, weather.summary.condition, 180),
                       kPageLeft + 2, kWeatherTop + 43);

    drawWeatherIcon(canvas_, weather.summary.conditionKind, kWidth / 2,
                    kWeatherTop + 56);

    canvas_.setFont(&fonts::efontKR_16_b);
    canvas_.setTextDatum(textdatum_t::top_right);
    canvas_.drawString(
        "평균 " + temperatureText(weather.summary.hasTemperature,
                                     weather.summary.temperatureC),
        kPageRight - 2, kWeatherTop + 45);

    canvas_.setFont(&fonts::efontKR_14_b);
    canvas_.setTextDatum(textdatum_t::top_left);
    const String temperatures =
        "최저 " + temperatureText(weather.summary.hasMinimumTemperature,
                                   weather.summary.minimumTemperatureC) +
        "   최고 " +
        temperatureText(weather.summary.hasMaximumTemperature,
                        weather.summary.maximumTemperatureC);
    canvas_.drawString(fitText(canvas_, temperatures, 330), kPageLeft + 2,
                       kWeatherTop + 87);
    canvas_.setTextDatum(textdatum_t::top_right);
    const String precipitation =
        weather.summary.hasPrecipitationProbability
            ? "강수확률 " +
                  String(weather.summary.precipitationProbability) + "%"
            : "강수확률 --%";
    canvas_.drawString(precipitation, kPageRight - 2, kWeatherTop + 87);
  }
  canvas_.clearClipRect();
  canvas_.setTextDatum(textdatum_t::top_left);
}

void DayBriefRenderer::drawCalendar(
    const CalendarFetchResult& calendar) {
  drawSectionRule(canvas_, kCalendarTop, "일정");
  canvas_.setClipRect(kPageLeft, kCalendarTop + 2,
                      kPageRight - kPageLeft, kNewsTop - kCalendarTop - 3);

  if (calendar.ok() && calendar.failedCalendarCount > 0) {
    canvas_.setFont(&fonts::efontKR_14);
    canvas_.setTextDatum(textdatum_t::top_right);
    canvas_.drawString("일부 캘린더 " + String(calendar.failedCalendarCount) +
                           "개 제외",
                       kPageRight - 2, kCalendarTop + 11);
  }

  canvas_.setTextDatum(textdatum_t::top_left);
  if (!calendar.ok()) {
    canvas_.setFont(&fonts::efontKR_16);
    canvas_.drawString(
        fitText(canvas_, sourceFailureText("일정", calendar.error),
                kPageRight - kPageLeft - 8),
        kPageLeft + 2, kCalendarTop + 55);
    canvas_.clearClipRect();
    return;
  }

  std::vector<const CalendarEvent*> events;
  events.reserve(calendar.events.size());
  for (const CalendarEvent& event : calendar.events) events.push_back(&event);
  std::stable_sort(events.begin(), events.end(),
                   [](const CalendarEvent* left, const CalendarEvent* right) {
                     if (left->allDay != right->allDay) return left->allDay;
                     if (left->timeKnown != right->timeKnown) {
                       return left->timeKnown;
                     }
                     if (left->startMinute != right->startMinute) {
                       return left->startMinute < right->startMinute;
                     }
                     return left->endMinute < right->endMinute;
                   });

  if (events.empty() && calendar.omittedEventCount == 0) {
    canvas_.setFont(&fonts::efontKR_16);
    canvas_.drawString("해당 날짜의 일정이 없습니다.", kPageLeft + 2,
                       kCalendarTop + 55);
    canvas_.clearClipRect();
    return;
  }

  const int rows = std::min<int>(events.size(), kMaximumEvents);
  constexpr int kRowsTop = kCalendarTop + 43;
  const bool compactRows = rows > 6;
  const int rowHeight = compactRows ? 23 : 31;
  for (int index = 0; index < rows; ++index) {
    const CalendarEvent& event = *events[index];
    const int rowY = kRowsTop + index * rowHeight;
    canvas_.setFont(&fonts::efontKR_14_b);
    canvas_.setTextDatum(textdatum_t::middle_left);
    canvas_.drawString(formatEventTime(event), kPageLeft + 2,
                       rowY + rowHeight / 2);
    canvas_.setFont(compactRows ? &fonts::efontKR_14 : &fonts::efontKR_16);
    const std::string detailText = calendar_core::formatEventDetail(
        std::string_view(event.title.c_str(), event.title.length()),
        std::string_view(event.location.c_str(), event.location.length()));
    const String detail(detailText.c_str());
    canvas_.drawString(fitText(canvas_, detail, kPageRight - 84), 78,
                       rowY + rowHeight / 2);
    canvas_.drawFastHLine(78, rowY + rowHeight - 1, kPageRight - 78,
                          TFT_BLACK);
  }

  const int hiddenStored = std::max<int>(0, events.size() - rows);
  const int hiddenTotal = hiddenStored + std::max(0, calendar.omittedEventCount);
  if (hiddenTotal > 0) {
    canvas_.setFont(&fonts::efontKR_14_b);
    canvas_.setTextDatum(textdatum_t::top_right);
    canvas_.drawString("외 " + String(hiddenTotal) +
                           (calendar.omittedCountIsLowerBound ? "건 이상" :
                                                                "건"),
                       kPageRight - 2, kNewsTop - 20);
  }
  canvas_.clearClipRect();
  canvas_.setTextDatum(textdatum_t::top_left);
}

void DayBriefRenderer::drawNews(const NewsFetchResult& news) {
  drawSectionRule(canvas_, kNewsTop, "주요 뉴스");
  canvas_.setClipRect(kPageLeft, kNewsTop + 2, kPageRight - kPageLeft,
                      kFortuneTop - kNewsTop - 3);
  canvas_.setTextDatum(textdatum_t::top_left);

  const String collectedAt = formatCollectedAt(news.metadata.fetchedAt);
  if (news.ok() && !collectedAt.isEmpty()) {
    canvas_.setFont(&fonts::efontKR_14_b);
    canvas_.setTextDatum(textdatum_t::top_right);
    canvas_.drawString(news.metadata.fromCache
                           ? "저장됨 · " + collectedAt
                           : collectedAt + " 수집",
                       kPageRight - 2, kNewsTop + 11);
    canvas_.setTextDatum(textdatum_t::top_left);
  }

  if (!news.ok()) {
    canvas_.setFont(&fonts::efontKR_16);
    canvas_.drawString(
        fitText(canvas_, sourceFailureText("뉴스", news.error),
                kPageRight - kPageLeft - 8),
        kPageLeft + 2, kNewsTop + 55);
    canvas_.clearClipRect();
    return;
  }
  if (!news.metadata.available || news.headlines.empty()) {
    canvas_.setFont(&fonts::efontKR_16);
    canvas_.drawString("표시할 주요 뉴스가 없습니다.", kPageLeft + 2,
                       kNewsTop + 55);
    canvas_.clearClipRect();
    return;
  }

  const int rows = std::min<int>(news.headlines.size(), kMaximumHeadlines);
  constexpr int kRowsTop = kNewsTop + 42;
  constexpr int kRowHeight = 41;
  for (int index = 0; index < rows; ++index) {
    const NewsHeadline& headline = news.headlines[index];
    const int rowY = kRowsTop + index * kRowHeight;
    canvas_.setFont(&fonts::efontKR_16_b);
    canvas_.drawString(String(index + 1) + ".", kPageLeft + 2, rowY + 1);
    canvas_.drawString(fitText(canvas_, headline.title,
                               kPageRight - kPageLeft - 42),
                       kPageLeft + 32, rowY + 1);
    canvas_.setFont(&fonts::efontKR_14);
    canvas_.setTextDatum(textdatum_t::top_right);
    canvas_.drawString(fitText(canvas_, headline.source, 260), kPageRight - 2,
                       rowY + 23);
    canvas_.drawFastHLine(kPageLeft + 32, rowY + kRowHeight - 1,
                          kPageRight - kPageLeft - 32, TFT_BLACK);
    canvas_.setTextDatum(textdatum_t::top_left);
  }
  canvas_.clearClipRect();
}

void DayBriefRenderer::drawFortune(const Fortune& fortune) {
  drawSectionRule(canvas_, kFortuneTop, "운세");
  canvas_.setClipRect(kPageLeft, kFortuneTop + 2,
                      kPageRight - kPageLeft,
                      kContentBottom - kFortuneTop - 3);

  const bool available = !fortune.zodiac.isEmpty() ||
                         !fortune.general.isEmpty() ||
                         !fortune.advice.isEmpty() ||
                         !fortune.luckyKeyword.isEmpty();
  if (!available) {
    canvas_.setFont(&fonts::efontKR_16);
    canvas_.drawString("해당 날짜의 운세 정보가 없습니다.", kPageLeft + 2,
                       kFortuneTop + 55);
    canvas_.clearClipRect();
    return;
  }

  canvas_.setFont(&fonts::efontKR_14_b);
  canvas_.setTextDatum(textdatum_t::top_right);
  canvas_.drawString(fitText(canvas_, fortune.zodiac, 250), kPageRight - 2,
                     kFortuneTop + 11);
  canvas_.setTextDatum(textdatum_t::top_left);
  canvas_.setFont(&fonts::efontKR_16);
  canvas_.drawString(fitText(canvas_, "총운  " + fortune.general,
                             kPageRight - kPageLeft - 4),
                     kPageLeft + 2, kFortuneTop + 43);
  canvas_.drawString(fitText(canvas_, "조언  " + fortune.advice,
                             kPageRight - kPageLeft - 4),
                     kPageLeft + 2, kFortuneTop + 72);
  canvas_.setFont(&fonts::efontKR_14_b);
  canvas_.drawString(fitText(canvas_, "행운 키워드  " + fortune.luckyKeyword,
                              kPageRight - kPageLeft - 4),
                      kPageLeft + 2, kFortuneTop + 103);
  canvas_.clearClipRect();
}

void DayBriefRenderer::drawMessageLines(const String& message, int x, int y,
                                        int maxWidth, int lineHeight,
                                        int maxLines) {
  String remaining = message;
  for (int line = 0; line < maxLines && !remaining.isEmpty(); ++line) {
    while (remaining.startsWith(" ")) remaining.remove(0, 1);
    if (line == maxLines - 1) {
      canvas_.drawString(fitText(canvas_, remaining, maxWidth), x,
                         y + line * lineHeight);
      return;
    }

    const int newline = remaining.indexOf('\n');
    const size_t segmentEnd =
        newline >= 0 ? static_cast<size_t>(newline) : remaining.length();
    size_t offset = 0;
    const size_t noSpace = remaining.length() + 1;
    size_t lastSpace = noSpace;
    while (offset < segmentEnd) {
      const size_t next = offset + utf8CodepointLength(remaining, offset);
      if (canvas_.textWidth(remaining.substring(0, next)) > maxWidth) break;
      if (remaining[offset] == ' ') lastSpace = offset;
      offset = next;
    }

    size_t lineEnd = offset;
    size_t consumed = offset;
    if (offset == segmentEnd) {
      consumed += newline >= 0 ? 1 : 0;
    } else if (lastSpace != noSpace) {
      lineEnd = lastSpace;
      consumed = lastSpace + 1;
    } else if (consumed == 0 && segmentEnd > 0) {
      consumed = utf8CodepointLength(remaining, 0);
      lineEnd = consumed;
    }
    String textLine = remaining.substring(0, lineEnd);
    textLine.trim();
    canvas_.drawString(textLine, x, y + line * lineHeight);
    remaining.remove(0, consumed);
  }
}

bool DayBriefRenderer::createFullCanvas() {
  canvas_.setPsram(true);
  canvas_.setColorDepth(4);
  if (canvas_.createSprite(kWidth, kHeight) == nullptr) return false;
  canvas_.setTextColor(TFT_BLACK, TFT_WHITE);
  canvas_.setTextDatum(textdatum_t::top_left);
  return true;
}

bool DayBriefRenderer::pushFullCanvasAndWait(
    FullRefreshMode refreshMode) {
  if (refreshMode == FullRefreshMode::Clean) {
    display_.setEpdMode(m5gfx::epd_quality);
    display_.clearDisplay(TFT_WHITE);
    display_.waitDisplay();
  }
  return pushCanvasAfterChangingSharedDisplayMode(canvas_, 0, 0,
                                                   m5gfx::epd_quality);
}

bool DayBriefRenderer::pushPartialCanvasAndWait(
    M5Canvas& partialCanvas, int x, int y,
    PartialRefreshMode refreshMode) {
  return pushCanvasAfterChangingSharedDisplayMode(
      partialCanvas, x, y, refreshMode == PartialRefreshMode::Fast
                                 ? m5gfx::epd_fast
                                 : m5gfx::epd_quality);
}

bool DayBriefRenderer::pushCanvasAfterChangingSharedDisplayMode(
    M5Canvas& source, int x, int y, m5gfx::epd_mode_t epdMode) {
  display_.setEpdMode(epdMode);
  source.pushSprite(x, y);
  display_.waitDisplay();
  const bool ready = !display_.displayBusy();
  if (!ready) Serial.println("EPD remained busy after DayBrief update.");
  return ready;
}
