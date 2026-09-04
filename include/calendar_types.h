#pragma once

#include <Arduino.h>

#include <vector>

struct CalendarEvent {
  String title;
  String location;
  bool allDay = false;
  // False when Google returned a timed event without a usable RFC 3339 range.
  // The event is still retained so a malformed time does not hide its title.
  bool timeKnown = true;
  // These flags describe whether the original event crosses the requested day.
  bool startsBeforeRequestedDay = false;
  bool endsAfterRequestedDay = false;
  // Minutes from the requested local-day boundary. Start is rounded down, end
  // is rounded up, and the interval is treated as [startMinute, endMinute).
  int startMinute = 0;
  int endMinute = 0;
};

enum class CalendarErrorKind {
  None,
  Transient,
  Authentication,
  Configuration,
  // Non-retryable remote errors and limits imposed by firmware policy.
  NonRetryable,
};

struct CalendarFetchResult {
  // Successfully fetched events; remains usable in a partial success.
  std::vector<CalendarEvent> events;
  // Overall failure detail; meaningful when errorKind is not None.
  String error;
  // Overall outcome. Individual calendar failures do not change it when at
  // least one calendar succeeds.
  CalendarErrorKind errorKind = CalendarErrorKind::None;
  // Selected calendars excluded because their complete fetch failed.
  int failedCalendarCount = 0;
  // Events observed but not stored because the storage limit was reached or
  // the event did not overlap the requested day after projection.
  int omittedEventCount = 0;
  // True when the count is only a lower bound because the 256-event limit left
  // at least one page or calendar unqueried. Failed calendars are counted above.
  bool omittedCountIsLowerBound = false;
  // A usable partial result can still warrant an automatic retry when one of
  // the selected calendars failed transiently.
  bool hasRetryablePartialFailure = false;

  // These describe the overall result, not individual failures in a usable
  // partial result. A partial success is ok() and is not retryable().
  bool ok() const { return errorKind == CalendarErrorKind::None; }
  bool retryable() const {
    return errorKind == CalendarErrorKind::Transient ||
           hasRetryablePartialFailure;
  }
};
