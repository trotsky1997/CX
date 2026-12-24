// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_protocol.hpp"
namespace cx::editor {
struct CompletionImportEdits {
    bool available = false;
    Json additional = nullptr;
    string main_prefix;
    string reason;
};
// Computes edits only in this exact owning buffer. A coincident insertion is
// composed into the main completion instead of returning overlapping edits.
CompletionImportEdits completion_import_edits(const string& source, const Json& origin,
                                             std::size_t main_begin, std::size_t main_end);
}
