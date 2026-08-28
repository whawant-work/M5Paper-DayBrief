#include "api_error_policy.h"

namespace calendar_core {
namespace {

bool contains(std::string_view value, std::string_view needle) {
  return value.find(needle) != std::string_view::npos;
}

}  // namespace

RetrySemantic classifyApiError(int httpStatus, std::string_view reason,
                               std::string_view lowercaseMessage, bool oauth) {
  if (httpStatus >= 200 && httpStatus < 300) return RetrySemantic::None;
  if (httpStatus == 429 || httpStatus >= 500) {
    return RetrySemantic::Transient;
  }
  if (httpStatus == 408 || reason == "rateLimitExceeded" ||
      reason == "userRateLimitExceeded" || reason == "quotaExceeded" ||
      (oauth && reason == "temporarily_unavailable")) {
    return RetrySemantic::Transient;
  }
  if (reason == "accessNotConfigured" || reason == "SERVICE_DISABLED" ||
      contains(lowercaseMessage, "has not been used") ||
      contains(lowercaseMessage, "disabled")) {
    return RetrySemantic::Configuration;
  }
  if (oauth &&
      (reason == "invalid_client" || reason == "unauthorized_client")) {
    return RetrySemantic::Configuration;
  }
  if (httpStatus == 401 || (oauth && reason == "invalid_grant")) {
    return RetrySemantic::Authentication;
  }
  if (reason == "insufficientPermissions" ||
      contains(lowercaseMessage, "insufficient authentication scopes")) {
    return RetrySemantic::Authentication;
  }
  return RetrySemantic::NonRetryable;
}

}  // namespace calendar_core
