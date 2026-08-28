#pragma once

#include <Arduino.h>

#include <utility>

#include "calendar_types.h"

class GoogleCalendarClient {
 public:
  CalendarFetchResult fetchDay(time_t dayStart, time_t dayEnd);

 private:
  struct ClientError {
    CalendarErrorKind kind = CalendarErrorKind::None;
    String message;

    ClientError() = default;
    ClientError(CalendarErrorKind errorKind, const String& errorMessage)
        : kind(errorKind), message(errorMessage) {}

    bool ok() const { return kind == CalendarErrorKind::None; }
  };

  struct HttpResult {
    int statusCode = 0;
    String body;
    // Authoritative when non-None; callers must not interpret statusCode/body.
    ClientError error;

    HttpResult() = default;
    HttpResult(int code, String responseBody,
               const ClientError& clientError)
        : statusCode(code),
          body(std::move(responseBody)),
          error(clientError) {}
  };

  struct CalendarInfo {
    String id;
    String displayName;
  };

  ClientError refreshAccessToken();
  ClientError fetchSelectedCalendars(std::vector<CalendarInfo>& calendars);
  ClientError fetchCalendarEvents(const CalendarInfo& calendar,
                                  time_t dayStart, time_t dayEnd,
                                   size_t maxEvents,
                                   std::vector<CalendarEvent>& events,
                                   int& omittedEventCount,
                                   bool& omittedCountIsLowerBound);
  HttpResult getJson(const String& url);
  bool consumeRequestBudget();

  String accessToken_;
  std::vector<CalendarInfo> selectedCalendars_;
  uint32_t fetchDeadlineMs_ = 0;
  uint16_t requestCount_ = 0;
};
