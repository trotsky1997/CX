// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "document.hpp"
#include <optional>

namespace cx::editor {

// Produces LSP CompletionItem[] for a cursor inside a cx.toml regex pattern
// object. The input position uses the same UTF-16 line/character convention as
// LSP and is converted with position_offset().
Json regex_pattern_completions(const string& text, const Json& position);

// Produces an optional LSP Location for a supported regex pattern object key.
// The location points to that key's definition in the current document.
std::optional<Json> regex_pattern_location(const string& uri,
                                           const string& text,
                                           const Json& position);

} // namespace cx::editor
