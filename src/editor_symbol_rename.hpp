// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_protocol.hpp"
#include <vector>

namespace cx::editor {

// Compiler-owned identity. Both fields must be populated and match exactly;
// spelling alone is never used to discover references.
struct SymbolIdentity {
    string provider;
    string id;
    bool operator==(const SymbolIdentity&) const = default;
};

// One compiler-confirmed declaration or reference. range uses LSP UTF-16
// positions and expected_version identifies the document snapshot it came from.
struct SymbolOccurrence {
    SymbolIdentity symbol;
    string uri;
    Json range;
    std::int64_t expected_version;
};

Json prepare_symbol_rename(const SymbolIdentity& symbol,
                           const string& replacement,
                           const std::vector<SymbolOccurrence>& occurrences,
                           const Json& documents);
Json typed_symbol_rename(Session&, const Json& params, bool prepare);
Json typed_document_highlight(Session&, const Json& params);

} // namespace cx::editor
