// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_protocol.hpp"

namespace cx::editor {
// Consume explicit CXC native module/import syntax observations. Module identities
// are resolved only against declarations in the same current workspace report.
// Source references are emitted only when their reported byte ranges still match
// the current document text and version.
Json cxc_native_module_facts(const Json& compiler_report, const Json& documents,
                             std::uint64_t snapshot);
// An optional explicitly supplied local observation report; no CXC module AST
// emitter or source-text semantic inference is claimed by this query.
Json native_module_query(const Session&, const Json& params);
} // namespace cx::editor
