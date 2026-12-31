// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "document.hpp"
#include "filesystem.hpp"
#include <string>
#include <vector>

namespace cx::msvc {

// Projects the effective, recorded native compiler argument vector. Arguments
// are already tokenized. Source and directory are supplied by the build graph.
// Relative option paths are resolved lexically against directory. No environment,
// response files, compiler defaults or filesystem contents are consulted.
// The result retains option order, spelling and duplicates. Unrecognized and
// incomplete arguments remain visible in unclassifiedArguments and uncertainties.
Json project_include_context(const Path& directory, const Path& source,
                             const std::vector<std::string>& arguments);

// Adapter for a recorded compile or syntax-check action with directory,
// arguments and metadata.source. A single response-file argument may be
// replaced by metadata.originalArguments when supplied. Invalid action fields
// throw std::invalid_argument. This adapter performs no response-file I/O.
Json project_include_context(const Json& action);

} // namespace cx::msvc
