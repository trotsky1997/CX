// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_protocol.hpp"
namespace cx::editor {
Json project_fact_bindings(const Session&, const string& generated_uri, const string& original_uri);
Json project_material_contexts(const Path& root, Json& limitations);
Json project_facts_request(Session&, const string& method, const Json& params);
}
