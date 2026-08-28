#include "kma_gateway_error.h"

namespace daybrief_core {
namespace {

bool contains(std::string_view body, std::string_view value) {
  return body.find(value) != std::string_view::npos;
}

bool hasReasonCode(std::string_view body, std::string_view code) {
  const size_t key = body.find("returnReasonCode");
  if (key == std::string_view::npos) return false;
  const std::string_view valueArea = body.substr(key, 64);
  return valueArea.find(code) != std::string_view::npos;
}

}  // namespace

KmaGatewayError parseKmaGatewayError(std::string_view body) {
  if (hasReasonCode(body, "31") ||
      contains(body, "DEADLINE_HAS_EXPIRED_ERROR")) {
    return KmaGatewayError::ExpiredServiceKey;
  }
  if (hasReasonCode(body, "30") ||
      contains(body, "SERVICE_KEY_IS_NOT_REGISTERED_ERROR")) {
    return KmaGatewayError::UnregisteredServiceKey;
  }
  if (contains(body, "SERVICE_KEY_IS_NULL")) {
    return KmaGatewayError::ServiceKeyMissing;
  }
  if (hasReasonCode(body, "20") || contains(body, "PERMISSION_DENIED") ||
      contains(body, "SERVICE_ACCESS_DENIED_ERROR")) {
    return KmaGatewayError::PermissionDenied;
  }
  if (hasReasonCode(body, "22") ||
      contains(body, "LIMITED_NUMBER_OF_SERVICE_REQUESTS_EXCEEDS_ERROR")) {
    return KmaGatewayError::DailyQuotaExceeded;
  }
  if (hasReasonCode(body, "23") ||
      contains(body,
               "LIMITED_NUMBER_OF_SERVICE_REQUESTS_PER_SECOND_EXCEEDS_ERROR")) {
    return KmaGatewayError::RateLimitExceeded;
  }
  if (hasReasonCode(body, "05") || contains(body, "SERVICETIMEOUT_ERROR")) {
    return KmaGatewayError::ServiceTimeout;
  }
  return KmaGatewayError::Unknown;
}

}  // namespace daybrief_core
