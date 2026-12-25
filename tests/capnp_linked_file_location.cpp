// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_link_imports.hpp>
#include <cassert>
#include <iostream>
#include <string>

namespace schema = cx::model::capnp::schema;

int main() {
    const std::string root="# root\n  @0xaabbccddeeff0011; using Other=import \"other\"; struct Root { child @0 :Other.Item; }";
    const std::string other="@0xaabbccddeeff0012; struct Item { value @0 :UInt16; }";
    unsigned loads=0;
    auto graph=schema::parse_import_graph("root",root,[&](std::string_view key,std::string_view)
        -> std::expected<schema::ImportSource,schema::Error> {
        ++loads;
        if(key!="other") return std::unexpected(schema::Error{{},"unexpected import"});
        return schema::ImportSource{"other",other};
    });
    assert(graph && loads==1 && graph->nodes.size()==2);
    auto linked=schema::link_import_graph(*graph);
    assert(linked && linked->document.file_id==0xaabbccddeeff0011ULL);
    assert(linked->document.file_id_location && linked->document.file_id_location->offset==root.find('@'));
    assert(linked->document.file_id_location->line==2 && linked->document.file_id_location->column==3);
    assert(graph->nodes[1].document.file_id_location && graph->nodes[1].document.file_id_location->offset==0);
    assert(linked->document.imports.empty() && linked->provenance.size()==2);
    auto synthetic=*graph;
    synthetic.nodes[0].document.file_id_location.reset();
    auto without_position=schema::link_import_graph(synthetic);
    assert(without_position && !without_position->document.file_id_location);
    graph={};
    assert(linked->document.file_id_location->offset==root.find('@'));
    assert(loads==1);
    std::cout << "PASS Capnp linked document retains root file ID source location\n";
}
