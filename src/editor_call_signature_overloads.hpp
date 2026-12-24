// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_protocol.hpp"

namespace cx::editor {
// Build signatureHelp from explicit compiler overload facts associated with the
// selected callee type. Returns null when the facts do not identify a complete
// overload set for this call.
Json signature_from_overloads(const Json& native_document, const string& text,
                              std::size_t callee_offset, const string& name,
                              std::size_t active_parameter,
                              const Json& selected_callee_type);
} // namespace cx::editor
