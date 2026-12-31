// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "msvc_response_reader.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace cx::msvc {

enum class LinkArgumentRole {
    output,
    library,
    search_path,
    debug_pdb,
    dependency,
    machine_runtime,
    other
};

// One logical argument, including a separate value when present. Indexes refer
// to the expanded argv, excluding the executable. All spelling is preserved.
struct LinkArgument {
    LinkArgumentRole role = LinkArgumentRole::other;
    std::size_t index = 0;
    std::vector<std::string> spelling;
    std::string value;
    bool missing_value = false;
};

// Classify an already tokenized argv. Unknown arguments remain in the result.
std::vector<LinkArgument> classify_msvc_link_arguments(
    const std::vector<std::string>& arguments);

// Tokenize response-file contents using the shared MSVC response reader.
// Nested @references remain unexpanded in this overload.
std::vector<LinkArgument> classify_msvc_link_response(
    std::string_view bytes);

// Expand @references through the shared reader before classification.
// Reader errors and resolver errors propagate to the caller.
std::vector<LinkArgument> classify_msvc_link_arguments(
    const std::vector<std::string>& arguments,
    const ResponsePathResolver& resolve,
    const ResponseLimits& limits = {});

} // namespace cx::msvc
