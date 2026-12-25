// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_protocol.hpp"
namespace cx::editor {
// Detail-only native observation on an existing local lexical completion.
// Never adds candidates, changes edits, or grants a stable identity.
bool enrich_local_completion_detail(const Session&, const string& uri,
    const Json& declaration, Json& item);
Json provider_symbol_completions(const Session&, const Json& params, const Json& source_model);
bool structured_completion_item(const Json& item);
bool completion_snippet_support(const Session&);
void defer_completion_metadata(const Session&, Json& items);
Json resolve_completion_item(const Session&, const Json& item);
}
