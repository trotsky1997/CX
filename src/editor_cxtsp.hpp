// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include "editor_protocol.hpp"
namespace cx::editor {
Session cxtsp_session(const Options&);
bool cxtsp_native_type(const Json&);
const Json* cxtsp_bound_document(const Session&,const string& uri);
Json cxtsp_capabilities(const Session&);
// Maps only source ranges explicitly supplied for exact current Cpp2 buffers.
std::optional<Json> cxtsp_mapped_type(const Session&, const Json& params, const string& field);
Json cxtsp_snapshot_query(const Session&, const Json& params);
int cxtsp(const Options&);
}
