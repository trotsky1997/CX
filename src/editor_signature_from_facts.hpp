// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_protocol.hpp"
namespace cx::editor {
Json signature_from_facts(const Json& native_document, const string& text,
                          std::size_t callee_offset, const string& name,
                          std::size_t active_parameter);
}
