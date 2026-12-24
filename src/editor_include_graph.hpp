// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_protocol.hpp"

namespace cx::editor {

// Build a deterministic include/import graph from the supplied unsaved documents.
// `documents` is an object keyed by document URI; each value has a string `text`
// and may have a string `path` and an array `includePaths` of search directories.
// `include_paths` is an optional array of additional search directories. Resolution
// is limited to entries in `documents`; no filesystem access is performed.
Json editor_include_graph(const Json& documents, const Json& include_paths = Json::array());
Json include_graph(Session&, const Json& params);
Json include_document_links(Session&, const Json& params);
Json rename_file_includes(const Session&, const Json& params);

} // namespace cx::editor
