#pragma once

#include <string_view>

namespace daybrief_core {

enum class KmaGatewayError {
  Unknown,
  ServiceKeyMissing,
  PermissionDenied,
  UnregisteredServiceKey,
  ExpiredServiceKey,
  DailyQuotaExceeded,
  RateLimitExceeded,
  ServiceTimeout,
};

// data.go.kr can return authentication failures as JSON or XML even when the
// requested response type is JSON. Only bounded response text is passed here.
KmaGatewayError parseKmaGatewayError(std::string_view body);

}  // namespace daybrief_core
