#include <unity.h>

#include "api_error_policy.h"

using calendar_core::RetrySemantic;
using calendar_core::classifyApiError;

namespace {

void assertSemantic(RetrySemantic expected, int status, const char* reason,
                    const char* message, bool oauth) {
  TEST_ASSERT_EQUAL_INT(static_cast<int>(expected),
                        static_cast<int>(classifyApiError(
                            status, reason, message, oauth)));
}

}  // namespace

void test_success_statuses_have_no_retry_semantic() {
  const int statuses[] = {200, 201, 204, 299};
  for (int status : statuses) {
    assertSemantic(RetrySemantic::None, status, "quotaExceeded", "disabled",
                   true);
  }
}

void test_transient_http_statuses_take_precedence() {
  const int statuses[] = {408, 429, 500, 503, 599};
  for (int status : statuses) {
    assertSemantic(RetrySemantic::Transient, status, "invalid_client",
                   "disabled", true);
  }
}

void test_transient_reasons_preserve_oauth_condition() {
  const char* reasons[] = {"rateLimitExceeded", "userRateLimitExceeded",
                           "quotaExceeded"};
  for (const char* reason : reasons) {
    assertSemantic(RetrySemantic::Transient, 400, reason, "", false);
  }
  assertSemantic(RetrySemantic::Transient, 400, "temporarily_unavailable", "",
                 true);
  assertSemantic(RetrySemantic::NonRetryable, 400, "temporarily_unavailable",
                 "", false);
}

void test_configuration_reasons_and_messages() {
  struct Case {
    const char* reason;
    const char* message;
    bool oauth;
  };
  const Case cases[] = {
      {"accessNotConfigured", "", false},
      {"SERVICE_DISABLED", "", false},
      {"", "calendar api has not been used in project", false},
      {"", "calendar api is disabled", false},
      {"invalid_client", "", true},
      {"unauthorized_client", "", true},
  };
  for (const Case& item : cases) {
    assertSemantic(RetrySemantic::Configuration, 400, item.reason,
                   item.message, item.oauth);
  }
  assertSemantic(RetrySemantic::NonRetryable, 400, "invalid_client", "",
                 false);
}

void test_authentication_status_reasons_and_messages() {
  assertSemantic(RetrySemantic::Authentication, 401, "", "", false);
  assertSemantic(RetrySemantic::Authentication, 400, "invalid_grant", "",
                 true);
  assertSemantic(RetrySemantic::NonRetryable, 400, "invalid_grant", "",
                 false);
  assertSemantic(RetrySemantic::Authentication, 403,
                 "insufficientPermissions", "", false);
  assertSemantic(RetrySemantic::Authentication, 403, "",
                 "request had insufficient authentication scopes", false);
}

void test_permanent_limits_forbidden_and_unknown_errors_are_nonretryable() {
  struct Case {
    int status;
    const char* reason;
  };
  const Case cases[] = {
      {403, "dailyLimitExceeded"},
      {403, "forbidden"},
      {400, "badRequest"},
      {404, "notFound"},
      {302, ""},
  };
  for (const Case& item : cases) {
    assertSemantic(RetrySemantic::NonRetryable, item.status, item.reason, "",
                   false);
  }
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_success_statuses_have_no_retry_semantic);
  RUN_TEST(test_transient_http_statuses_take_precedence);
  RUN_TEST(test_transient_reasons_preserve_oauth_condition);
  RUN_TEST(test_configuration_reasons_and_messages);
  RUN_TEST(test_authentication_status_reasons_and_messages);
  RUN_TEST(test_permanent_limits_forbidden_and_unknown_errors_are_nonretryable);
  return UNITY_END();
}
