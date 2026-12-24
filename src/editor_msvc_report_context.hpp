// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "native_toolchain_context_selection.hpp"

namespace cx::editor {

// Projects recorded MSVC contexts into rows accepted by
// select_native_toolchain_context. The result owns its JSON data. No paths are
// resolved, commands launched, or files read. Incomplete records are omitted.
// Duplicate identities are retained so selection can report ambiguity.
Json msvc_report_native_toolchain_rows(const Json& report);
// Select an explicit recorded native toolchain context using the common identity.
Json native_toolchain_context_query(const Json& params);

} // namespace cx::editor
