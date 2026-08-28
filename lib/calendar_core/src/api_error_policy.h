#pragma once

#include <string_view>

namespace calendar_core {

enum class RetrySemantic {
  None,
  Transient,
  Authentication,
  Configuration,
  NonRetryable,
};

// message must already be lowercased by the caller.
RetrySemantic classifyApiError(int httpStatus, std::string_view reason,
                               std::string_view lowercaseMessage, bool oauth);

}  // namespace calendar_core
