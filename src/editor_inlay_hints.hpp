// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_protocol.hpp"
#include "editor_code_lens.hpp"

namespace cx::editor {
// The adapters consume explicit document-local facts only.
// autoTypes entries contain a range and a type string. A types entry may
// also be used when its kind is "auto" and it has the same fields.
// calls entries contain arguments with a range and either parameterName or
// parameterIndex. An index refers to the call's parameters array, whose
// entries contain a name. All ranges use LSP UTF-16 positions.
Json prepare_inlay_hints(const Json& document, const Json& facts, const Json& range,
                         std::size_t limit);
Json adapt_inlay_hints(const Json& hints, const Json& capabilities);
Json inlay_hints(Session& session, const Json& params, std::size_t limit);
Json resolve_inlay_hint(Session& session, const Json& hint);
} // namespace cx::editor
