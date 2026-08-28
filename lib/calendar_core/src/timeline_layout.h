#pragma once

#include <cstddef>
#include <vector>

namespace calendar_core {

struct TimelineLayoutConfig {
  int startMinute;
  int endMinute;
  int minimumEventPixelHeight;
};

struct TimelineEventInput {
  size_t index;
  bool allDay;
  int startMinute;
  int endMinute;
};

struct TimelineLayoutItem {
  size_t index;
  int lane;
  int laneCount;
  int clippedStart;
  int clippedEnd;
  int visualStart;
  int visualEnd;
};

std::vector<TimelineLayoutItem> buildTimelineLayout(
    const std::vector<TimelineEventInput>& events, int timelineHeightPixels,
    const TimelineLayoutConfig& config);

}  // namespace calendar_core
