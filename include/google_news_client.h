#pragma once

#include <Arduino.h>

#include "daybrief_types.h"

class GoogleNewsClient {
 public:
  // Returns at most six current hard-news headlines from multiple RSS feeds.
  NewsFetchResult fetchLatest(time_t now);
};
