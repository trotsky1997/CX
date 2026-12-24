// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "editor_protocol.hpp"

namespace cx::editor {

// Query explicit CXC report-local type identities. Generated CPP2 locations and
// original source provenance are returned separately.
Json cpp2_type_occurrences(const Session& session, const Json& params);

} // namespace cx::editor
