#pragma once

#include <M5Unified.h>

#include "calendar_types.h"
#include "daybrief_types.h"
#include "display_types.h"

class DayBriefRenderer {
 public:
  explicit DayBriefRenderer(M5GFX& display) : display_(display) {}

  void begin();
  bool hasExpectedDisplaySize() const;
  bool showBriefing(const CalendarFetchResult& calendar,
                    const WeatherFetchResult& weather,
                    const NewsFetchResult& news, const Fortune& fortune,
                    const HeaderStatus& headerStatus,
                    FullRefreshMode refreshMode);
  bool showError(const String& message, const HeaderStatus& headerStatus,
                 FullRefreshMode refreshMode);
  bool updateBatteryStatus(const BatteryStatus& batteryStatus,
                           PartialRefreshMode refreshMode);
  bool updateLoadingStatus(const tm* localDate);
  bool updateHeaderStatus(const HeaderStatus& headerStatus);

 private:
  M5GFX& display_;
  M5Canvas canvas_{&display_};

  void drawHeaderLeft(M5Canvas& target, const HeaderStatus& headerStatus);
  void drawHeader(const HeaderStatus& headerStatus);
  void drawBatteryBlock(M5Canvas& target, int originX, int originY,
                        const BatteryStatus& batteryStatus);
  String batteryStatusText(const BatteryStatus& batteryStatus) const;
  void drawWeather(const WeatherFetchResult& weather);
  void drawCalendar(const CalendarFetchResult& calendar);
  void drawNews(const NewsFetchResult& news);
  void drawFortune(const Fortune& fortune);
  void drawMessageLines(const String& message, int x, int y, int maxWidth,
                        int lineHeight, int maxLines);
  bool createFullCanvas();
  bool pushFullCanvasAndWait(FullRefreshMode refreshMode);
  bool pushPartialCanvasAndWait(M5Canvas& partialCanvas, int x, int y,
                                PartialRefreshMode refreshMode);
  bool pushCanvasAfterChangingSharedDisplayMode(M5Canvas& source, int x, int y,
                                                 m5gfx::epd_mode_t epdMode);
};
