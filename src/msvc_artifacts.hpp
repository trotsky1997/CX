// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "msvc_backend.hpp"
namespace cx::msvc {
// Consume completed normal execution records. No paths are opened or guessed.
// Companion products require an explicit declaration and an observed output.
Json completed_artifact_report(const Json& plan,const Json& execution);
}
