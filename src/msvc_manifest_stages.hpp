// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "msvc_backend.hpp"
namespace cx::msvc {
Json manifest_stages(const Path& root, Json units, const Json& native, const Json& settings,
                     const Json& abi, const Path& output_directory, int standard, bool pending_generators,
                     const Json& toolchain);
}
