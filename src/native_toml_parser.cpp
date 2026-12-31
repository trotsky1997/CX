// SPDX-License-Identifier: Apache-2.0
#include "native_toml_parser_internal.hpp"
#include <utility>

namespace cx::toml_native {
namespace {
bool line_end(Reader& reader) {
    // Current token is final value/header delimiter.
    if (!reader.advance(LexMode::key) || !reader.skip_horizontal(LexMode::key)) return false;
    if (reader.token.kind==LexKind::comment && !reader.advance(LexMode::key)) return false;
    if (reader.token.kind==LexKind::end) return true;
    if (reader.token.kind!=LexKind::newline)
        return reader.fail(ParseError::expected_line_end,reader.token.span.begin);
    return reader.advance(LexMode::key);
}
bool document_trivia(Reader& reader) {
    while (reader.token.kind==LexKind::horizontal || reader.token.kind==LexKind::comment ||
           reader.token.kind==LexKind::newline)
        if (!reader.advance(LexMode::key)) return false;
    return true;
}
bool table_header(Reader& reader,Tree& tree,NodeId& current) {
    const auto begin=reader.token.span.begin;
    if (!reader.advance(LexMode::key)) return false;
    const bool array=reader.token.kind==LexKind::square_open;
    if (array && !reader.advance(LexMode::key)) return false;
    if (!reader.skip_horizontal(LexMode::key)) return false;
    std::vector<KeyPart> path;
    if (!parse_key_path(reader,path)) return false;
    if (reader.token.kind!=LexKind::square_close)
        return reader.fail(ParseError::expected_header_close,reader.token.span.begin);
    if (array) {
        // The two closing square brackets are adjacent, not whitespace-separated.
        if (!reader.advance(LexMode::key)) return false;
        if (reader.token.kind!=LexKind::square_close)
            return reader.fail(ParseError::expected_header_close,reader.token.span.begin);
    }
    const SourceSpan header{begin,reader.token.span.end};
    const auto r=tree.header(path,array,header);
    if (r.issue.code!=ParseError::none) return reader.fail(r.issue);
    current=r.table;
    return line_end(reader);
}
bool key_value(Reader& reader,Tree& tree,NodeId current) {
    std::vector<KeyPart> path;
    if (!parse_key_path(reader,path)) return false;
    if (reader.token.kind!=LexKind::equal)
        return reader.fail(ParseError::expected_equal,reader.token.span.begin);
    if (!reader.advance(LexMode::value) || !reader.skip_horizontal(LexMode::value)) return false;
    const auto value=parse_value(reader,tree,0);
    if (value==no_node) return false;
    const auto r=tree.put_key(current,path,value);
    if (r.code!=ParseError::none) return reader.fail(r);
    return line_end(reader);
}
} // namespace
bool parse_document(std::string_view source,Tree& output,ParseDiagnostic& diagnostic,ParseLimits limits) {
    output=Tree(limits);
    diagnostic=ParseDiagnostic{};
    if (source.size()>limits.max_bytes) {
        diagnostic.code=ParseError::resource_limit;
        return false;
    }
    Reader reader(source,limits);
    Tree tree(limits);
    if (!reader.advance(LexMode::key)) {
        diagnostic=reader.diagnostic;
        return false;
    }
    const auto start=reader.token.span.begin;
    const auto root=tree.add(NodeKind::table,{start,start});
    if (root==no_node) {
        reader.fail(ParseError::resource_limit,start);
        diagnostic=reader.diagnostic;
        diagnostic.node_limit=tree.node_limit_exceeded();
        return false;
    }
    auto current=root;
    for (;;) {
        if (!document_trivia(reader)) break;
        if (reader.token.kind==LexKind::end) {
            tree.node(root).span.end=reader.token.span.end;
            output=std::move(tree);
            return true;
        }
        if (reader.token.kind==LexKind::square_open) {
            if (!table_header(reader,tree,current)) break;
        } else if (!key_value(reader,tree,current)) break;
    }
    diagnostic=reader.diagnostic;
    diagnostic.node_limit=tree.node_limit_exceeded();
    return false;
}
} // namespace cx::toml_native
