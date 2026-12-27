// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "native_toml_parser.hpp"

namespace cx::toml_native {
class Reader {
    std::string_view source_;
    Lexer lexer_;
public:
    LexToken token;
    ParseDiagnostic diagnostic;
    ParseLimits limits;
    explicit Reader(std::string_view source,ParseLimits bounds)
        : source_(source),lexer_(source),limits(bounds) {}
    bool advance(LexMode mode);
    bool skip_horizontal(LexMode mode);
    bool fail(ParseError code,SourcePoint point);
    bool fail(TreeIssue issue);
    bool scalar_failure(ScalarResult scalar);
    std::string_view raw() const;
};
// Current token is first key, after horizontal trivia. Leaves the first
// non-dot delimiter as current, or a terminal diagnostic.
bool parse_key_path(Reader& reader,std::vector<KeyPart>& path);
// Current token is the first value (after horizontal trivia); on success
// leaves current at last value token, and caller reads next grammar context.
NodeId parse_value(Reader& reader,Tree& tree,std::size_t depth);
} // namespace cx::toml_native
