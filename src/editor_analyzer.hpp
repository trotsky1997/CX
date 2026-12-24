// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_protocol.hpp"
namespace cx::editor {
bool analyzer_enabled(const Session&);
Json editor_analyzer_request(const Session&, const string& method, const Json& params);
std::optional<Json> editor_analyzer_type(const Session&, const string& uri, const Json& range, const string& field);
}
