// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_protocol.hpp"
namespace cx::editor {
// Explicit, local search roots only. No interpreter/environment discovery.
Json python_local_search_paths(const Session&, const string& source_uri);
Json resolve_python_local_import(const Session&, const string& source_uri, const Json& module_descriptor);
}
