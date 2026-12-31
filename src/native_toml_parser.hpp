// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "native_toml_tree.hpp"
#include "native_toml_lexer.hpp"

namespace cx::toml_native {
struct ParseDiagnostic {
    ParseError code=ParseError::none;
    SourcePoint point;
    bool has_related=false;
    SourcePoint related;
    LexError lexical=LexError::none;
    ScalarStatus scalar=ScalarStatus::valid;
    bool node_limit=false;
};
// Publishes an owning tree only after whole source acceptance. Offsets
// refer to the caller's source, not a retained view. Failure clears output.
bool parse_document(std::string_view source,Tree& output,ParseDiagnostic& diagnostic,ParseLimits limits={});
} // namespace cx::toml_native
