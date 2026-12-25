// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_protocol.hpp"
namespace cx::editor {
// Preserve ordinary workspace search and lazily resolve only explicit current
// provider symbol identities. Lexical/local symbols keep their full locations.
Json native_workspace_symbols(Session&, const Json& params);
// Bind existing search rows to explicit current identities. Kept separate
// from generic search so the same projection can be exercised directly.
Json bind_workspace_symbol_locations(Session&, Json rows);
Json resolve_workspace_symbol(Session&, const Json& symbol);
}
