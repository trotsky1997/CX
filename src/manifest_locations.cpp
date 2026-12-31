// SPDX-License-Identifier: Apache-2.0
#include "manifest_toml_detail.hpp"
#include "project_model_work.hpp"
#include "cxfmt.hpp"

namespace cx {
namespace {
using namespace toml_native;

bool ordinary_manifest(const Path &file) {
    return !fs::is_symlink(file) && fs::is_regular_file(file) &&
           fs::file_size(file) <= project_manifest_bytes;
}

void charge_node() {
    project_model_count(&ProjectModelWork::manifestNodes, 1, project_manifest_nodes,
                        "manifest TOML node budget exceeded (262144)");
}

bool prefix_of_field(const string &prefix, const string &field) {
    if (prefix.size() > field.size() || field.compare(0, prefix.size(), prefix) != 0)
        return false;
    return field.size() == prefix.size() || field[prefix.size()] == '.' || field[prefix.size()] == '[';
}

void collect_fields(const Tree &tree, NodeId id, const string &key, const string &file,
                    Json &fields, unsigned depth) {
    charge_node();
    if (depth > 96)
        fail("toml", "nesting limit exceeded in " + file);
    const auto &node = tree.node(id);
    if (node.kind == NodeKind::table && node.child_count) {
        const auto prefix = key.empty() ? "" : key + ".";
        for (auto i = node.first_child; i != no_node; i = tree.entry(i).next) {
            const auto &entry = tree.entry(i);
            collect_fields(tree, entry.value, prefix + toml_key(entry.key), file, fields, depth + 1);
        }
        return;
    }
    const auto pos = node.span.begin;
    fields[key] = {{"file", file}, {"field", key}, {"line", pos.line}, {"column", pos.column},
                   {"value", toml_detail::to_json(tree, id, file, depth)}};
}
} // namespace

Json manifest_location(const Path &file, const string &field, bool key_position) {
    ProjectModelScope scope;
    if (!ordinary_manifest(file))
        return nullptr;
    Tree tree;
    const auto origin = u8(file);
    toml_detail::read_tree(read_manifest_text(file), origin, tree);
    // Compare whole paths built from decoded keys. Quoted dots and literal
    // brackets must not be confused with table or array boundaries.
    Json best;
    string path;
    NodeId current = 0;
    for (unsigned depth = 0; ; ++depth) {
        charge_node();
        if (depth > 96 || path == field)
            break;
        const auto &parent = tree.node(current);
        size_t index = 0;
        NodeId matched = no_node;
        for (auto i = parent.first_child; i != no_node; i = tree.entry(i).next, ++index) {
            const auto &entry = tree.entry(i);
            const auto next = entry.keyed ? (path.empty() ? "" : path + ".") + toml_key(entry.key)
                                          : path + "[" + std::to_string(index) + "]";
            if (!prefix_of_field(next, field))
                continue;
            matched = entry.value;
            const auto pos = entry.keyed && (key_position || next != field)
                                 ? entry.key_span.begin : tree.node(matched).span.begin;
            best = {{"file", origin}, {"line", pos.line}, {"column", pos.column}, {"field", next}};
            path = next;
            break;
        }
        if (matched == no_node)
            break;
        current = matched;
    }
    return best;
}

Json toml_locations(const Path &file, const Path &root) {
    ProjectModelScope scope;
    if (!ordinary_manifest(file))
        fail("toml", "invalid manifest " + u8(file));
    const auto relative = u8(file.lexically_relative(root));
    Tree tree;
    toml_detail::read_tree(read_manifest_text(file), relative, tree);
    Json fields = Json::object();
    collect_fields(tree, 0, "", relative, fields, 0);
    return fields;
}

string format_toml(const string &text, const string &origin) {
    const auto result = fmt::format(toml_detail::bytes(text), fmt::Language::toml);
    if (!result.ok) {
        const auto &error = result.diagnostics.front();
        fail("toml", origin + ":" + std::to_string(error.position.line) + ":" +
            std::to_string(error.position.column) + ": " + error.message);
    }
    return result.text;
}
} // namespace cx
