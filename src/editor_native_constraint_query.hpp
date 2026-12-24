// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_protocol.hpp"

namespace cx::editor {

// Query explicitly supplied native CXC constraint facts for a snapshot-bound
// report unit and type id. The query does not infer Python or other language
// semantics from source text.
Json native_constraint_query(const Session& session, const Json& params);
// Normal protocol entry: reads only facts bound to the current open buffer.
// Metadata-only template declarations retain their real point and no type id.
Json native_context_query(const Session& session, const Json& params);

} // namespace cx::editor
