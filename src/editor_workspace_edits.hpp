// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_protocol.hpp"
#include <set>

namespace cx::editor {

// Plan an LSP WorkspaceEdit using the current open documents. Rename operations
// are accepted only when oldUri is present in local_file_uris, an explicit set
// of locally owned file identities supplied by the caller.
Json plan_workspace_edit(const Json& workspace_edit,
                         const Json& documents,
                         const std::set<string>& local_file_uris = {});

} // namespace cx::editor
