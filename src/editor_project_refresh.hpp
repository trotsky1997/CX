// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_protocol.hpp"
namespace cx::editor {
Json project_material_contexts(const Path& root, Json& limitations);
Json project_facts_request(Session&, const string& method, const Json& params);
}
