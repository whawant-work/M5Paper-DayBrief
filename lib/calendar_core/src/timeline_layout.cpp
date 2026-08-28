#include "timeline_layout.h"

#include <algorithm>
#include <vector>

namespace calendar_core {

std::vector<TimelineLayoutItem> buildTimelineLayout(
    const std::vector<TimelineEventInput>& events, int timelineHeightPixels,
    const TimelineLayoutConfig& config) {
  std::vector<TimelineEventInput> visibleEvents;
  if (timelineHeightPixels <= 0 || config.minimumEventPixelHeight <= 0 ||
      config.startMinute < 0 || config.endMinute <= config.startMinute ||
      config.endMinute > 24 * 60) {
    return {};
  }

  visibleEvents.reserve(events.size());
  for (const TimelineEventInput& event : events) {
    if (!event.allDay && event.endMinute > event.startMinute &&
        event.endMinute > config.startMinute &&
        event.startMinute < config.endMinute) {
      visibleEvents.push_back(event);
    }
  }
  std::stable_sort(visibleEvents.begin(), visibleEvents.end(),
                   [](const TimelineEventInput& left,
                      const TimelineEventInput& right) {
                     if (left.startMinute != right.startMinute) {
                       return left.startMinute < right.startMinute;
                     }
                     return left.endMinute < right.endMinute;
                   });

  std::vector<TimelineLayoutItem> layout;
  layout.reserve(visibleEvents.size());
  std::vector<int> laneEnds;
  size_t clusterStart = 0;
  int clusterEnd = -1;
  const auto finishCluster = [&]() {
    const int laneCount = std::max<int>(1, laneEnds.size());
    for (size_t i = clusterStart; i < layout.size(); ++i) {
      layout[i].laneCount = laneCount;
    }
  };

  const int timelineMinutes = config.endMinute - config.startMinute;
  const long long calculatedMinimumMinutes =
      (static_cast<long long>(config.minimumEventPixelHeight) *
           timelineMinutes +
       timelineHeightPixels - 1) /
      timelineHeightPixels;
  const int minimumVisualMinutes = static_cast<int>(
      std::min<long long>(timelineMinutes, calculatedMinimumMinutes));
  for (const TimelineEventInput& event : visibleEvents) {
    const int clippedStart = std::max(event.startMinute, config.startMinute);
    const int clippedEnd = std::min(event.endMinute, config.endMinute);
    int visualStart = clippedStart;
    int visualEnd = std::min(
        config.endMinute,
        std::max(clippedEnd, clippedStart + minimumVisualMinutes));
    if (visualEnd - visualStart < minimumVisualMinutes) {
      visualStart =
          std::max(config.startMinute, visualEnd - minimumVisualMinutes);
    }

    if (!layout.empty() && visualStart >= clusterEnd) {
      finishCluster();
      laneEnds.clear();
      clusterStart = layout.size();
      clusterEnd = -1;
    }

    int lane = 0;
    while (lane < static_cast<int>(laneEnds.size()) &&
           laneEnds[lane] > visualStart) {
      ++lane;
    }
    if (lane == static_cast<int>(laneEnds.size())) {
      laneEnds.push_back(visualEnd);
    } else {
      laneEnds[lane] = visualEnd;
    }
    clusterEnd = std::max(clusterEnd, visualEnd);
    layout.push_back({event.index, lane, 1, clippedStart, clippedEnd,
                      visualStart, visualEnd});
  }
  if (!layout.empty()) finishCluster();
  return layout;
}

}  // namespace calendar_core
