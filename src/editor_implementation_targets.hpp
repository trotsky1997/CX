// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_protocol.hpp"

namespace cx::editor {

// Explicit compiler identities. All three fields participate in equality.
// kind is entity, declaration, or type. IDs must distinguish overloads.
struct NavigationIdentity {
    string provider, kind, id;
    bool operator==(const NavigationIdentity&) const = default;
};

struct NavigationTargets {
    Json locations = Json::array();
    // False when the provider has not supplied a complete answer or a target
    // cannot be bound to a current source document.
    bool complete = false;
    // Populated only when every returned Location has an explicit,
    // valid and unambiguous target selection range.
    Json links = Json::array();
};

// Resolve against the current buffers in documents. Each buffer has text and
// version. The provider's navigation data has this shape:
//   snapshot: integer
//   documents: { uri: { version: integer, sourceText: string } }
//   occurrences: [{ uri, range, identity: { provider, kind, id } }]
//   targets: [{ identity, uri, range, selectionRange? }]
//   relations: [{ source: identity, method: implementation|typeDefinition,
//                 targets: [identity], complete: boolean }]
// Ranges use LSP UTF-16 positions. A target range is the source location of
// the identified declaration or type. An empty complete relation is meaningful.
// Only explicitly bound current buffers are eligible for locations.
NavigationTargets resolve_navigation_targets(const Json& documents,
    const Json& navigation, std::uint64_t snapshot, const string& uri,
    const Json& position, const string& method);

// Handles textDocument/implementation and textDocument/typeDefinition.
// Route both methods here and advertise implementationProvider and
// typeDefinitionProvider when the compiler supplies implementationNavigation.
Json lsp_implementation_targets(Session&, const string& method, const Json& params);

} // namespace cx::editor
