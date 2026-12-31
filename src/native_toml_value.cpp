// SPDX-License-Identifier: Apache-2.0
#include "native_toml_parser_internal.hpp"
#include <utility>

namespace cx::toml_native {
namespace {
NodeId rejected(Reader& r, ParseError code, SourcePoint point) {
    r.fail(code, point);
    return no_node;
}
NodeId add(Reader& r, Tree& tree, NodeKind kind) {
    const auto id = tree.add(kind, r.token.span);
    if (id == no_node) r.fail(ParseError::resource_limit, r.token.span.begin);
    return id;
}
NodeKind scalar_kind(ScalarKind kind) {
    switch (kind) {
    case ScalarKind::integer: return NodeKind::integer;
    case ScalarKind::floating: return NodeKind::floating;
    case ScalarKind::boolean: return NodeKind::boolean;
    case ScalarKind::offset_date_time: return NodeKind::offset_date_time;
    case ScalarKind::local_date_time: return NodeKind::local_date_time;
    case ScalarKind::local_date: return NodeKind::local_date;
    case ScalarKind::local_time: return NodeKind::local_time;
    }
    // All possible ScalarKind enumerators are mapped above. Only a
    // successfully parsed scalar can reach this function.
    __builtin_trap();
}
bool array_trivia(Reader& r) {
    while (r.token.kind == LexKind::horizontal || r.token.kind == LexKind::newline ||
           r.token.kind == LexKind::comment)
        if (!r.advance(LexMode::value)) return false;
    return true;
}
bool inline_trivia(Reader& r, LexMode mode) {
    if (!r.skip_horizontal(mode)) return false;
    if (r.token.kind == LexKind::newline || r.token.kind == LexKind::comment)
        return r.fail(ParseError::inline_newline, r.token.span.begin);
    return true;
}
NodeId close(Reader& r, Tree& tree, NodeId id) {
    tree.node(id).span.end = r.token.span.end;
    return id;
}

NodeId array_value(Reader& r, Tree& tree, std::size_t depth) {
    const auto id = add(r, tree, NodeKind::array);
    if (id == no_node || !r.advance(LexMode::value) || !array_trivia(r)) return no_node;
    if (r.token.kind == LexKind::square_close) return close(r, tree, id);
    for (;;) {
        const auto child = parse_value(r, tree, depth + 1);
        if (child == no_node) return no_node;
        if (!tree.append_array(id, child))
            return rejected(r, ParseError::resource_limit, tree.node(child).span.begin);
        if (!r.advance(LexMode::value) || !array_trivia(r)) return no_node;
        if (r.token.kind == LexKind::square_close) return close(r, tree, id);
        if (r.token.kind != LexKind::comma)
            return rejected(r, ParseError::expected_comma_or_close, r.token.span.begin);
        if (!r.advance(LexMode::value) || !array_trivia(r)) return no_node;
        // Arrays alone allow a terminating comma, including following
        // comments and newlines. A second comma is not a value.
        if (r.token.kind == LexKind::square_close) return close(r, tree, id);
    }
}

NodeId inline_value(Reader& r, Tree& tree, std::size_t depth) {
    const auto id = add(r, tree, NodeKind::table);
    if (id == no_node) return no_node;
    tree.node(id).table_origin = TableOrigin::inline_table;
    if (!r.advance(LexMode::key) || !inline_trivia(r, LexMode::key)) return no_node;
    if (r.token.kind == LexKind::brace_close) return close(r, tree, id);
    std::vector<KeyPart> path;
    for (;;) {
        if (!parse_key_path(r, path) || !inline_trivia(r, LexMode::key)) return no_node;
        if (r.token.kind != LexKind::equal)
            return rejected(r, ParseError::expected_equal, r.token.span.begin);
        if (!r.advance(LexMode::value) || !inline_trivia(r, LexMode::value)) return no_node;
        const auto child = parse_value(r, tree, depth + 1);
        if (child == no_node) return no_node;
        // Same decoded key-path identity and conflict rules as a normal
        // table assignment. Completed nested inline values cannot be
        // reopened, even within the outer inline table's braces.
        const auto issue = tree.put_key(id, path, child);
        if (issue.code != ParseError::none) { r.fail(issue); return no_node; }
        if (!r.advance(LexMode::value) || !inline_trivia(r, LexMode::value)) return no_node;
        if (r.token.kind == LexKind::brace_close) return close(r, tree, id);
        if (r.token.kind != LexKind::comma)
            return rejected(r, ParseError::expected_comma_or_close, r.token.span.begin);
        if (!r.advance(LexMode::key) || !inline_trivia(r, LexMode::key)) return no_node;
        // A closing brace here is an expected-key failure. TOML 1.0
        // forbids terminating commas in inline tables.
    }
}
}

NodeId parse_value(Reader& r, Tree& tree, std::size_t depth) {
    if (r.diagnostic.code != ParseError::none) return no_node;
    if (depth > r.limits.max_depth)
        return rejected(r, ParseError::resource_limit, r.token.span.begin);
    if (r.token.kind == LexKind::square_open) return array_value(r, tree, depth);
    if (r.token.kind == LexKind::brace_open) return inline_value(r, tree, depth);
    if (r.token.kind == LexKind::string) {
        const auto id = add(r, tree, NodeKind::string);
        if (id != no_node) tree.node(id).text = std::move(r.token.decoded);
        return id;
    }
    if (r.token.kind == LexKind::scalar) {
        const auto value = parse_scalar(r.raw());
        if (value.status != ScalarStatus::valid) { r.scalar_failure(value); return no_node; }
        const auto id = add(r, tree, scalar_kind(value.kind));
        if (id != no_node) tree.node(id).scalar = value;
        return id;
    }
    return rejected(r, ParseError::expected_value, r.token.span.begin);
}
} // namespace cx::toml_native
