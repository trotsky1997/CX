// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_protocol.hpp"
namespace cx::editor {
// Current provider links plus the existing open-document include graph. Explicit
// links may carry targetKey resolved only from this document's linkTargets map.
Json native_document_links(Session&, const Json& params, std::size_t limit = 512);
Json resolve_document_link(Session&, const Json& link);
}
