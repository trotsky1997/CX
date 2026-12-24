// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_protocol.hpp"

namespace cx::editor {

// Pure adapters. Inputs are document-local facts; these functions never inspect
// the filesystem, invoke a command, or infer facts from source text.
Json prepare_code_lenses(const Json& document, const Json& facts, std::size_t limit = 256);
Json prepare_inlay_hints(const Json& document, const Json& facts, const Json& range,
                         std::size_t limit = 512);
Json adapt_code_lenses(const Json& lenses, const Json& capabilities);
Json adapt_inlay_hints(const Json& hints, const Json& capabilities);

// Session adapters use the current unsaved document and its corresponding facts.
Json code_lenses(Session&, const Json& params, std::size_t limit = 256);
Json resolve_code_lens(Session&, const Json& lens);
Json inlay_hints(Session&, const Json& params, std::size_t limit = 512);

} // namespace cx::editor
