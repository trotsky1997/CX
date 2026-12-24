// SPDX-License-Identifier: Apache-2.0
#include "support/cx/model/capnp_import_types.hpp"

#include <cassert>

using namespace cx::model::capnp::schema;

int main() {
    ImportGraph graph;
    ImportNode root;
    root.identity = "root";
    Declaration outer; outer.name = "Outer"; outer.kind = Kind::structure;
    Declaration inner; inner.name = "Inner"; inner.kind = Kind::enumeration;
    outer.nested.push_back(inner);
    root.document.declarations.push_back(outer);
    ImportNode imported;
    imported.identity = "dep";
    Declaration remote; remote.name = "Remote"; remote.kind = Kind::enumeration;
    imported.document.declarations.push_back(remote);
    graph.nodes = {root, imported};
    graph.aliases["root"]["Alias"] = 1;

    auto nested = resolve_declaration(graph, 0, "Outer.Inner");
    assert(nested && nested->kind == Kind::enumeration);
    assert(declaration_at(graph, *nested)->name == "Inner");
    auto imported_type = resolve_type(graph, 0, Type{"Alias.Remote", {}});
    assert(imported_type && imported_type->declaration->node_index == 1);
    auto list = resolve_type(graph, 0, Type{"List", {Type{"List", {Type{"Text", {}}}}}});
    assert(list && list->arguments[0].arguments[0].primitive == PrimitiveKind::text);
    assert(!resolve_type(graph, 0, Type{"Missing", {}}));
}
