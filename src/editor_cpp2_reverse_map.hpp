// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "editor_protocol.hpp"
#include <optional>
#include <vector>

namespace cx::editor {

enum class Cpp2ReverseMapStatus { current, ambiguous, stale, unsupported };

struct Cpp2ReverseMapResult {
    Cpp2ReverseMapStatus status = Cpp2ReverseMapStatus::unsupported;
    // Explicit generated locations, retained even when mappings conflict.
    std::vector<Json> locations;
};

// Query an explicit originalRange in sourceMaps. Both documents must be open
// and bound to the current provider snapshot, version and source text.
// No files are read and no mapping is inferred between endpoints.
Cpp2ReverseMapResult cpp2_reverse_map(const Session& session, const string& original_uri,
                                      const Json& range,
                                      std::optional<std::uint64_t> snapshot = std::nullopt);
Json cpp2_reverse_map_request(const Session&, const Json& params);

} // namespace cx::editor
