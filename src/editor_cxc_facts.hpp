// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_protocol.hpp"

namespace cx::editor {
// Import cxc.editor-facts.v1, diagnostic/overload v1, or normalized editor facts
// against explicit current buffers. Native source points remain zero-length
// observations; they do not grant symbol identities or identifier ranges.
// Unmatched or incomplete observations are reported in `limitations`.
Json cxc_type_facts(const Json& compiler_report, const Json& documents,
                   std::uint64_t snapshot, const Path& compiler_directory = {});
} // namespace cx::editor
