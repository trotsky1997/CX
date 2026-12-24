// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_workspace_diagnostics.hpp"
#include <cstddef>
#include <functional>

namespace cx::editor {
// Callbacks run synchronously on the caller's session thread. The notification
// callback receives a complete JSON-RPC notification for immediate delivery.
// The cancellation callback must refer to the current request.
using WorkspaceDiagnosticNotify = std::function<void(const Json&)>;
using WorkspaceDiagnosticCancelled = std::function<bool()>;

// Returns the ordinary workspace diagnostic response when no partial token is
// supplied. With a partial token, sends bounded reports and returns an empty
// items array. Throws RpcFault(-32800) on cancellation.
Json native_workspace_diagnostics_with_progress(
    Session&, const Json& params,
    const WorkspaceDiagnosticNotify& notify,
    const WorkspaceDiagnosticCancelled& cancelled,
    std::size_t batch_size = 32);
} // namespace cx::editor
