// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_protocol.hpp"
namespace cx::editor {
// Explicit provider input; this adapter performs no Python execution/inference.
Json python_type_record_facts(const Json& report);
Json normalize_python_type_records(const Json& records);
bool python_type_record_reference(const Json& value);
// Owns an ordinary TSP Type graph. References target definitions in that same
// response; wire IDs are separated by document within the current snapshot.
Json python_type_record_response(const Session&, const string& uri, const Json& document, const Json& value);
}
