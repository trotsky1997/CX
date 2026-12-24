// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_protocol.hpp"

namespace cx::editor {
// Returns overload records owned by the current provider snapshot.
Json native_overload_set(const Session&, const Json& params);
} // namespace cx::editor
