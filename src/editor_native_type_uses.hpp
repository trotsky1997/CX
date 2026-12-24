// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_protocol.hpp"

namespace cx::editor {

// Find direct references to a report-local type in current imported CXC facts.
Json native_type_uses(const Session& session, const Json& params);

} // namespace cx::editor
