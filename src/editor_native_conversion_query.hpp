// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "editor_protocol.hpp"

namespace cx::editor {
// Query exact current provider observations at an LSP UTF-16 position or range.
Json native_conversion_query(const Session& session, const Json& params);
}
