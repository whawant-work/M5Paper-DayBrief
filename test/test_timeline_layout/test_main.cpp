#include <unity.h>

#include <cstddef>
#include <vector>

#include "timeline_layout.h"

using calendar_core::TimelineEventInput;
using calendar_core::TimelineLayoutConfig;
using calendar_core::TimelineLayoutItem;
using calendar_core::buildTimelineLayout;

namespace {

constexpr TimelineLayoutConfig kDefaultConfig{7 * 60, 20 * 60, 26};

const TimelineLayoutItem& byIndex(const std::vector<TimelineLayoutItem>& items,
                                  size_t index) {
  for (const TimelineLayoutItem& item : items) {
    if (item.index == index) return item;
  }
  TEST_FAIL_MESSAGE("layout item not found");
  return items[0];
}

}  // namespace

void test_filters_all_day_outside_and_invalid_events() {
  const std::vector<TimelineEventInput> events = {
      {0, true, 480, 540},  {1, false, 300, 420},
      {2, false, 1200, 1260}, {3, false, 600, 600},
      {4, false, 700, 650}, {5, false, 419, 421},
      {6, false, 1199, 1201},
  };
  const auto result = buildTimelineLayout(events, 780, kDefaultConfig);
  TEST_ASSERT_EQUAL_UINT(2, result.size());
  TEST_ASSERT_EQUAL_UINT(5, result[0].index);
  TEST_ASSERT_EQUAL_UINT(6, result[1].index);
}

void test_clips_to_seven_through_twenty_timeline() {
  const std::vector<TimelineEventInput> events = {
      {10, false, 360, 480}, {11, false, 1140, 1260}};
  const auto result = buildTimelineLayout(events, 780, kDefaultConfig);
  const auto& early = byIndex(result, 10);
  const auto& late = byIndex(result, 11);
  TEST_ASSERT_EQUAL_INT(420, early.clippedStart);
  TEST_ASSERT_EQUAL_INT(480, early.clippedEnd);
  TEST_ASSERT_EQUAL_INT(1140, late.clippedStart);
  TEST_ASSERT_EQUAL_INT(1200, late.clippedEnd);
}

void test_expands_short_events_to_minimum_visual_height() {
  const std::vector<TimelineEventInput> events = {
      {0, false, 480, 481}, {1, false, 600, 601}};
  const auto fullHeight = buildTimelineLayout(events, 780, kDefaultConfig);
  TEST_ASSERT_EQUAL_INT(480, byIndex(fullHeight, 0).visualStart);
  TEST_ASSERT_EQUAL_INT(506, byIndex(fullHeight, 0).visualEnd);

  const auto halfHeight = buildTimelineLayout(events, 390, kDefaultConfig);
  TEST_ASSERT_EQUAL_INT(600, byIndex(halfHeight, 1).visualStart);
  TEST_ASSERT_EQUAL_INT(652, byIndex(halfHeight, 1).visualEnd);

  const auto nonDivisibleHeight =
      buildTimelineLayout(events, 500, kDefaultConfig);
  TEST_ASSERT_EQUAL_INT(641, byIndex(nonDivisibleHeight, 1).visualEnd);

  const auto veryLargeHeight =
      buildTimelineLayout(events, 2147483647, kDefaultConfig);
  TEST_ASSERT_EQUAL_INT(601, byIndex(veryLargeHeight, 1).visualEnd);
}

void test_shifts_minimum_visual_interval_back_at_timeline_end() {
  const std::vector<TimelineEventInput> events = {{0, false, 1199, 1201}};
  const auto result = buildTimelineLayout(events, 780, kDefaultConfig);
  TEST_ASSERT_EQUAL_INT(1199, result[0].clippedStart);
  TEST_ASSERT_EQUAL_INT(1200, result[0].clippedEnd);
  TEST_ASSERT_EQUAL_INT(1174, result[0].visualStart);
  TEST_ASSERT_EQUAL_INT(1200, result[0].visualEnd);
}

void test_assigns_first_available_lane_and_cluster_lane_count() {
  const std::vector<TimelineEventInput> events = {
      {0, false, 480, 600},
      {1, false, 490, 520},
      {2, false, 530, 560},
  };
  const auto result = buildTimelineLayout(events, 780, kDefaultConfig);
  TEST_ASSERT_EQUAL_INT(0, byIndex(result, 0).lane);
  TEST_ASSERT_EQUAL_INT(1, byIndex(result, 1).lane);
  TEST_ASSERT_EQUAL_INT(1, byIndex(result, 2).lane);
  for (const auto& item : result) TEST_ASSERT_EQUAL_INT(2, item.laneCount);
}

void test_touching_visual_intervals_form_separate_clusters() {
  const std::vector<TimelineEventInput> events = {
      {0, false, 480, 540}, {1, false, 500, 530},
      {2, false, 540, 600}};
  const auto result = buildTimelineLayout(events, 780, kDefaultConfig);
  TEST_ASSERT_EQUAL_INT(2, byIndex(result, 0).laneCount);
  TEST_ASSERT_EQUAL_INT(2, byIndex(result, 1).laneCount);
  TEST_ASSERT_EQUAL_INT(1, byIndex(result, 2).laneCount);
  TEST_ASSERT_EQUAL_INT(0, byIndex(result, 2).lane);
}

void test_minimum_visual_intervals_participate_in_lane_collisions() {
  const std::vector<TimelineEventInput> events = {
      {0, false, 480, 481}, {1, false, 490, 491}};
  const auto result = buildTimelineLayout(events, 780, kDefaultConfig);
  TEST_ASSERT_EQUAL_INT(0, byIndex(result, 0).lane);
  TEST_ASSERT_EQUAL_INT(1, byIndex(result, 1).lane);
  TEST_ASSERT_EQUAL_INT(2, byIndex(result, 0).laneCount);
  TEST_ASSERT_EQUAL_INT(2, byIndex(result, 1).laneCount);
}

void test_sort_is_stable_and_deterministic() {
  const std::vector<TimelineEventInput> events = {
      {30, false, 600, 660}, {10, false, 480, 540},
      {11, false, 480, 540}, {20, false, 480, 510},
  };
  const auto first = buildTimelineLayout(events, 780, kDefaultConfig);
  const auto second = buildTimelineLayout(events, 780, kDefaultConfig);
  const size_t expected[] = {20, 10, 11, 30};
  TEST_ASSERT_EQUAL_UINT(4, first.size());
  TEST_ASSERT_EQUAL_UINT(first.size(), second.size());
  for (size_t i = 0; i < first.size(); ++i) {
    TEST_ASSERT_EQUAL_UINT(expected[i], first[i].index);
    TEST_ASSERT_EQUAL_UINT(first[i].index, second[i].index);
    TEST_ASSERT_EQUAL_INT(first[i].lane, second[i].lane);
    TEST_ASSERT_EQUAL_INT(first[i].laneCount, second[i].laneCount);
    TEST_ASSERT_EQUAL_INT(first[i].visualStart, second[i].visualStart);
    TEST_ASSERT_EQUAL_INT(first[i].visualEnd, second[i].visualEnd);
  }
}

void test_nonpositive_timeline_height_returns_empty_layout() {
  const std::vector<TimelineEventInput> events = {{0, false, 480, 540}};
  TEST_ASSERT_TRUE(buildTimelineLayout(events, 0, kDefaultConfig).empty());
  TEST_ASSERT_TRUE(buildTimelineLayout(events, -1, kDefaultConfig).empty());
}

void test_clamps_extreme_minimum_height_to_timeline() {
  const std::vector<TimelineEventInput> events = {{0, false, 600, 601}};
  const TimelineLayoutConfig config{420, 1200, 2147483647};
  const auto result = buildTimelineLayout(events, 1, config);
  TEST_ASSERT_EQUAL_UINT(1, result.size());
  TEST_ASSERT_EQUAL_INT(420, result[0].visualStart);
  TEST_ASSERT_EQUAL_INT(1200, result[0].visualEnd);
}

void test_uses_caller_timeline_range() {
  const std::vector<TimelineEventInput> events = {
      {0, false, 300, 360}, {1, false, 360, 420}, {2, false, 1080, 1140}};
  const TimelineLayoutConfig config{360, 1080, 32};
  const auto result = buildTimelineLayout(events, 720, config);
  TEST_ASSERT_EQUAL_UINT(1, result.size());
  TEST_ASSERT_EQUAL_UINT(1, result[0].index);
  TEST_ASSERT_EQUAL_INT(360, result[0].clippedStart);
  TEST_ASSERT_EQUAL_INT(420, result[0].clippedEnd);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_filters_all_day_outside_and_invalid_events);
  RUN_TEST(test_clips_to_seven_through_twenty_timeline);
  RUN_TEST(test_expands_short_events_to_minimum_visual_height);
  RUN_TEST(test_shifts_minimum_visual_interval_back_at_timeline_end);
  RUN_TEST(test_assigns_first_available_lane_and_cluster_lane_count);
  RUN_TEST(test_touching_visual_intervals_form_separate_clusters);
  RUN_TEST(test_minimum_visual_intervals_participate_in_lane_collisions);
  RUN_TEST(test_sort_is_stable_and_deterministic);
  RUN_TEST(test_nonpositive_timeline_height_returns_empty_layout);
  RUN_TEST(test_clamps_extreme_minimum_height_to_timeline);
  RUN_TEST(test_uses_caller_timeline_range);
  return UNITY_END();
}
