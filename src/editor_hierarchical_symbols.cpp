// SPDX-License-Identifier: Apache-2.0
#include "editor_hierarchical_symbols.hpp"
#include "editor_current.hpp"
#include <algorithm>
#include <cstdint>
#include <map>
#include <set>
#include <vector>

namespace cx::editor {
namespace {
struct Position {
    std::size_t line, character;
};
bool before(Position a, Position b) {
    return a.line < b.line || (a.line == b.line && a.character < b.character);
}
struct Span { Position start, end; };
bool contains(Span outer, Span inner) {
    return !before(inner.start, outer.start) && !before(outer.end, inner.end);
}

// Record only UTF-16 boundaries that correspond to complete UTF-8 scalars.
// CRLF is one line break, and a trailing line break creates an empty line.
using Boundaries = std::vector<std::set<std::size_t>>;
bool boundaries(const string& text, Boundaries& lines) {
    lines.emplace_back();
    lines.back().insert(0);
    std::size_t column = 0;
    for (std::size_t i = 0; i < text.size();) {
        unsigned char c = static_cast<unsigned char>(text[i]);
        if (c == '\r' || c == '\n') {
            ++i;
            if (c == '\r' && i < text.size() && text[i] == '\n') ++i;
            lines.emplace_back();
            lines.back().insert(0);
            column = 0;
            continue;
        }
        unsigned count;
        std::uint32_t scalar;
        if (c < 0x80) { count = 1; scalar = c; }
        else if (c >= 0xc2 && c <= 0xdf) { count = 2; scalar = c & 0x1f; }
        else if (c >= 0xe0 && c <= 0xef) { count = 3; scalar = c & 0x0f; }
        else if (c >= 0xf0 && c <= 0xf4) { count = 4; scalar = c & 0x07; }
        else return false;
        if (count > text.size() - i) return false;
        for (unsigned j = 1; j < count; ++j) {
            unsigned char d = static_cast<unsigned char>(text[i + j]);
            if ((d & 0xc0) != 0x80) return false;
            scalar = (scalar << 6) | (d & 0x3f);
        }
        if ((count == 2 && scalar < 0x80) ||
            (count == 3 && scalar < 0x800) ||
            (count == 4 && scalar < 0x10000) ||
            scalar > 0x10ffff || (scalar >= 0xd800 && scalar <= 0xdfff)) return false;
        column += scalar > 0xffff ? 2 : 1;
        lines.back().insert(column);
        i += count;
    }
    return true;
}
bool natural(const Json& j, std::size_t& value) {
    if (!j.is_number_integer()) return false;
    if (j.is_number_unsigned()) {
        auto n = j.get<std::uint64_t>();
        if (n > static_cast<std::size_t>(-1)) return false;
        value = static_cast<std::size_t>(n);
    } else {
        auto n = j.get<std::int64_t>();
        if (n < 0 || static_cast<std::uint64_t>(n) > static_cast<std::size_t>(-1)) return false;
        value = static_cast<std::size_t>(n);
    }
    return true;
}
bool position(const Json& j, const Boundaries& lines, Position& p) {
    if (!j.is_object() || !j.contains("line") || !j.contains("character") ||
        !natural(j.at("line"), p.line) || !natural(j.at("character"), p.character)) return false;
    return p.line < lines.size() && lines[p.line].count(p.character) != 0;
}
bool span(const Json& j, const Boundaries& lines, Span& r) {
    return j.is_object() && j.contains("start") && j.contains("end") &&
        position(j.at("start"), lines, r.start) && position(j.at("end"), lines, r.end) &&
        !before(r.end, r.start);
}
bool hierarchy_supported(const Session& s) {
    const Json* p = &s.client_capabilities;
    for (const char* key : {"textDocument", "documentSymbol", "hierarchicalDocumentSymbolSupport"}) {
        if (!p->is_object() || !p->contains(key)) return false;
        p = &p->at(key);
    }
    return p->is_boolean() && p->get<bool>();
}
bool deprecated_tag_supported(const Session& s) {
    const Json* p = &s.client_capabilities;
    for (const char* key : {"textDocument", "documentSymbol", "tagSupport", "valueSet"}) {
        if (!p->is_object() || !p->contains(key)) return false;
        p = &p->at(key);
    }
    if (!p->is_array()) return false;
    for (const auto& value : *p)
        if (value.is_number_integer() && value == 1) return true;
    return false;
}
struct Symbol {
    string id, parent;
    Span extent;
    Json item;
};
}

Json native_document_symbols(Session& s, const Json& params) {
    string uri;
    const Json& doc = current_editor_document(s, params, uri);
    const Json* facts = current_editor_provider_document(s, uri);
    Json result = Json::array();
    if (!facts || !facts->is_object() || !facts->contains("sourceText") || facts->at("sourceText") != doc.at("text") ||
        !s.provider_facts.contains("snapshot") || s.provider_facts.at("snapshot") != s.snapshot || !facts->contains("symbols") ||
        !facts->at("symbols").is_array() || !doc.contains("text") || !doc.at("text").is_string()) return result;
    Boundaries lines;
    if (!boundaries(doc.at("text").get<string>(), lines)) return result;
    const Json& input = facts->at("symbols");
    // Normalized provider facts can carry explicit children as well as
    // flat parentId edges. Preserve the tree evidence rather than
    // guessing ancestry from spelling or overlapping declarations.
    struct Row { const Json* value; const Json* structural_parent; };
    constexpr std::size_t max_symbols = 16384;
    std::vector<Row> pending, rows;
    if (input.size() > max_symbols) return result;
    for (auto it = input.rbegin(); it != input.rend(); ++it) pending.push_back({&*it, nullptr});
    while (!pending.empty()) {
        auto row = pending.back(); pending.pop_back();
        rows.push_back(row);
        const auto& e = *row.value;
        if (e.is_object() && e.contains("children") && e.at("children").is_array()) {
            const auto& children = e.at("children");
            if (children.size() > max_symbols - rows.size() - pending.size()) return result;
            for (auto it = children.rbegin(); it != children.rend(); ++it) pending.push_back({&*it, row.value});
        }
    }
    const bool deprecated_tag = deprecated_tag_supported(s);
    // Ambiguous IDs cannot safely identify a parent, even if one entry is malformed.
    std::map<string, std::size_t> counts;
    for (const auto& row : rows) {
        const auto& entry = *row.value;
        if (entry.is_object() && entry.contains("id") && entry.at("id").is_string())
            ++counts[entry.at("id").get<string>()];
    }
    std::vector<Symbol> symbols;
    std::map<string, std::size_t> index;
    for (const auto& row : rows) {
        const auto& e = *row.value;
        if (!e.is_object() || !e.contains("id") || !e.at("id").is_string() ||
            !e.contains("name") || !e.at("name").is_string() ||
            !e.contains("kind") || !e.contains("range") || !e.contains("selectionRange")) continue;
        string id = e.at("id").get<string>();
        string name = e.at("name").get<string>();
        if (id.empty() || counts[id] != 1 || name.empty()) continue;
        if (e.contains("uri") && (!e.at("uri").is_string() ||
            document_uri_key(e.at("uri").get<string>()) != uri)) continue;
        if (e.contains("version") && e.at("version") != doc.at("version")) continue;
        string parent;
        if (e.contains("parentId") && !e.at("parentId").is_null()) {
            if (!e.at("parentId").is_string()) continue;
            parent = e.at("parentId").get<string>();
            if (parent.empty()) continue;
        }
        if (row.structural_parent) {
            const auto& explicit_parent = *row.structural_parent;
            if (!explicit_parent.is_object() || !explicit_parent.contains("id") ||
                !explicit_parent.at("id").is_string()) continue;
            const auto structural_id = explicit_parent.at("id").get<string>();
            if (structural_id.empty() || (e.contains("parentId") && parent != structural_id)) continue;
            parent = structural_id;
        }
        std::size_t kind;
        Span range, selection;
        if (!natural(e.at("kind"), kind) || kind < 1 || kind > 26 ||
            !span(e.at("range"), lines, range) || !span(e.at("selectionRange"), lines, selection) ||
            !contains(range, selection)) continue;
        Json item = {{"name", name}, {"kind", kind}, {"range", e.at("range")},
                     {"selectionRange", e.at("selectionRange")}};
        if (e.contains("detail") && e.at("detail").is_string()) item["detail"] = e.at("detail");
        if (e.contains("deprecated") && e.at("deprecated").is_boolean()) {
            item["deprecated"] = e.at("deprecated");
            if (deprecated_tag && e.at("deprecated").get<bool>())
                item["tags"] = Json::array({1});
        }
        index[id] = symbols.size();
        symbols.push_back({id, parent, range, std::move(item)});
    }
    // Check every ancestor. Missing parents, cycles and ranges outside their
    // explicit parent invalidate the entire affected chain.
    std::vector<bool> valid(symbols.size(), false);
    for (std::size_t i = 0; i < symbols.size(); ++i) {
        std::set<std::size_t> seen;
        std::size_t current = i;
        while (seen.insert(current).second) {
            const auto& child = symbols[current];
            if (child.parent.empty()) { valid[i] = true; break; }
            auto p = index.find(child.parent);
            if (p == index.end() || !contains(symbols[p->second].extent, child.extent)) break;
            current = p->second;
        }
    }
    if (!hierarchy_supported(s)) {
        for (std::size_t i = 0; i < symbols.size(); ++i) {
            if (!valid[i]) continue;
            const auto& sym = symbols[i];
            Json flat = {{"name", sym.item.at("name")}, {"kind", sym.item.at("kind")},
                         {"location", {{"uri", uri}, {"range", sym.item.at("range")}}}};
            if (!sym.parent.empty()) flat["containerName"] = symbols[index.at(sym.parent)].item.at("name");
            if (sym.item.contains("deprecated")) flat["deprecated"] = sym.item.at("deprecated");
            if (sym.item.contains("tags")) flat["tags"] = sym.item.at("tags");
            result.push_back(std::move(flat));
        }
        return result;
    }
    std::vector<std::vector<std::size_t>> children(symbols.size());
    std::vector<std::size_t> roots;
    for (std::size_t i = 0; i < symbols.size(); ++i) {
        if (!valid[i]) continue;
        if (symbols[i].parent.empty()) roots.push_back(i);
        else children[index.at(symbols[i].parent)].push_back(i);
    }
    // Assemble bottom-up without recursive C++ calls. Provider order is retained
    // among siblings, including when children precede parents in the input.
    std::vector<std::size_t> order = roots;
    for (std::size_t i = 0; i < order.size(); ++i)
        for (auto child : children[order[i]]) order.push_back(child);
    for (auto it = order.rbegin(); it != order.rend(); ++it) {
        auto i = *it;
        if (!children[i].empty()) {
            Json array = Json::array();
            for (auto child : children[i]) array.push_back(std::move(symbols[child].item));
            symbols[i].item["children"] = std::move(array);
        }
    }
    for (auto root : roots) result.push_back(std::move(symbols[root].item));
    return result;
}
} // namespace cx::editor
