// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_protocol.hpp"

namespace cx::editor {

// Provider input is session.provider_facts.documents, keyed by document URI.
// Each document has an integer version and may have sourceText. Its symbols
// use LSP name, kind, range and selectionRange fields. Callable symbols must
// additionally carry a nonempty string symbolId, unique across the snapshot.
// Symbol IDs identify declarations, including overloads, and must be consistent
// across all documents in the snapshot. Children may contain nested symbols.
//
// A document's optional calls array contains objects with callerId, calleeId
// and range. Both IDs reference symbolId values. The range is the compiler's
// call-site range in the containing document, which must contain the caller.
// Coordinates are zero-based UTF-16 LSP positions. Each entry represents an
// explicit compiler-resolved call. Unresolved calls must be omitted. Recursive
// calls and multiple call sites are supported. Names and ordinary references
// never establish edges. Facts must describe the current session snapshot.
//
// Only open, current documents are considered. Item data is opaque LSP data
// and must be returned unchanged by clients. The optional limit parameter or
// configuration.limits.callHierarchy bounds returned items (default 200,
// maximum 1000). Each item has at most 1000 distinct call-site ranges.
Json native_call_hierarchy(const Session& session, const string& method, const Json& params);

} // namespace cx::editor
