// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
namespace cx::msvc {
// Expand only explicitly supplied @files. Top-level paths use directory;
// nested paths use the containing file. No environment or tool invocation.
Json import_response_arguments(const Json& arguments, const Path& directory);
}
