// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_protocol.hpp"
namespace cx::editor {
// Pull diagnostics for the current open buffers and clear previously reported
// buffers that closed. No workspace scan, compiler launch or unopened analysis.
Json native_workspace_diagnostics(Session&, const Json& params);
}
