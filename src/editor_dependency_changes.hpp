// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_protocol.hpp"
namespace cx::editor {
// Uses declared dependencies and current local document/project identities.
// A relevant change conservatively invalidates derived workspace facts; no
// dependency completeness or compiler execution is invented.
Json editor_dependency_changes(Session&, const Json& changes, bool advance_snapshot = true);
// Applies protocol document-identity notifications only. Does not rename,
// create, delete, or read files on disk.
Json editor_file_operations(Session&, const string& method, const Json& params);
}
