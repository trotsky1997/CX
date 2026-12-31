// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "native_toml_parser.hpp"

namespace cx::manifest_edit {
struct Range {
    std::size_t begin = 0;
    std::size_t end = 0;
};

struct Site {
    bool present = false;
    bool nested = false;
    toml_native::TableOrigin origin = toml_native::TableOrigin::root;
    Range section;
    std::vector<Range> removal;
};

// Consume an entire assignment or header, keeping an optional BOM and
// trailing comment. Only look for '#' after the complete value, even for
// multiline strings, arrays with internal comments and inline tables.
inline Range declaration(std::string_view text, const toml_native::SourceSpan &span) {
    auto first = span.begin.byte;
    while (first && text[first - 1] != '\n')
        --first;
    if (!first)
        first = toml_native::SourceCursor(text).bom_bytes();
    auto last = span.end.byte;
    while (last < text.size() && text[last] != '#') {
        if (text[last++] == '\n')
            break;
    }
    return {first, last};
}

// A table header has no body span. Descend only into separate declarations.
// Implicit and dotted parents own no line. Other tables can be interleaved.
inline void collect(std::string_view text, const toml_native::Tree &tree, toml_native::NodeId id,
                    std::vector<Range> &ranges) {
    using namespace toml_native;
    const auto &node = tree.node(id);
    if (node.kind == NodeKind::table && node.table_origin != TableOrigin::inline_table) {
        if (node.table_origin == TableOrigin::explicit_header ||
            node.table_origin == TableOrigin::aot_element)
            ranges.push_back(declaration(text, node.span));
    } else if (node.kind != NodeKind::array || node.array_origin != ArrayOrigin::array_of_tables) {
        ranges.push_back(declaration(text, node.span));
        return;
    }
    for (auto i = node.first_child; i != no_node; i = tree.entry(i).next)
        collect(text, tree, tree.entry(i).value, ranges);
}

// Private syntax pass for edit_toml. Keep only byte offsets into the original
// source. Manifest value policy and semantic round-trip checks stay with it.
inline bool locate(const toml_native::Tree &tree, std::string_view text,
                   std::string_view section, std::string_view key,
                   Site &site, toml_native::ParseDiagnostic &error) {
    using namespace toml_native;
    site = Site{};
    const auto found = tree.lookup(0, section);
    if (found.limit) {
        error.code = ParseError::resource_limit;
        return false;
    }
    if (found.entry == no_node)
        return true;
    const auto &table = tree.node(tree.entry(found.entry).value);
    if (table.kind != NodeKind::table)
        return true;
    site.present = true;
    site.origin = table.table_origin;
    site.section = {table.span.begin.byte, table.span.end.byte};
    if (site.origin == TableOrigin::inline_table)
        return true;
    for (auto i = table.first_child; i != no_node; i = tree.entry(i).next) {
        const auto &entry = tree.entry(i);
        const auto &child = tree.node(entry.value);
        if (child.kind == NodeKind::table && child.table_origin != TableOrigin::inline_table)
            site.nested = true;
        if (std::string_view(entry.key.data(), entry.key.size()) == key)
            collect(text, tree, entry.value, site.removal);
    }
    return true;
}
inline bool locate(std::string_view text, std::string_view section, std::string_view key,
                   Site &site, toml_native::ParseDiagnostic &error) {
    toml_native::Tree tree;
    site = Site{};
    return toml_native::parse_document(text, tree, error) &&
           locate(tree, text, section, key, site, error);
}
} // namespace cx::manifest_edit
