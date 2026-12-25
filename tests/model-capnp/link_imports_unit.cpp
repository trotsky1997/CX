// SPDX-License-Identifier: Apache-2.0
#include "unit.hpp"
#include <cx/model/capnp_link_imports.hpp>
#include <cx/model/capnp_bound_codegen.hpp>

#include <string>
#include <algorithm>
#include <fstream>
#include <iostream>
#include <unordered_map>

namespace schema = cx::model::capnp::schema;

int main(int argc,char** argv) {
    CHECK(argc==1||argc==2);
    const std::string root = R"(@0xb102030405060708;
        using A = import "a";
        using B = import "b";
        struct Item { value @0 :UInt32; }
        struct Root {
            items @0 :List(A.Item);
            other @1 :B.Item;
            state @2 :A.State = ready;
            struct Nested { item @0 :Item; }
            nested @3 :Nested;
        }
    )";
    const std::unordered_map<std::string, std::string> sources{
        {"a", R"(@0xb102030405060709;
            using C = import "c";
            enum State { ready @0; busy @1; }
            struct Item {
                state @0 :State;
                children @1 :List(C.Item);
                struct Inner { value @0 :UInt16; }
                inner @2 :Inner;
            }
        )"},
        {"b", R"(@0xb10203040506070a;
            struct Item { value @0 :Text; }
        )"},
        {"c", R"(@0xb10203040506070b;
            struct Item { value @0 :UInt64; }
        )"}
    };
    auto loader = [&](std::string_view key, std::string_view)
        -> std::expected<schema::ImportSource, schema::Error> {
        auto it = sources.find(std::string(key));
        if (it == sources.end()) return std::unexpected(schema::Error{{}, "unknown source"});
        return schema::ImportSource{it->first, it->second};
    };
    auto graph = schema::parse_import_graph("root", root, loader);
    CHECK(graph);
    auto linked = schema::link_import_graph(*graph);
    CHECK(linked);
    CHECK(linked->document.imports.empty());
    CHECK(linked->document.file_id == graph->nodes.front().document.file_id);
    CHECK(linked->document.declarations.front().name == "Item");
    CHECK(linked->provenance.size() == 8);

    auto linked_name = [&](const std::string& origin, const std::string& original) {
        for (const auto& row : linked->provenance)
            if (row.origin == origin && row.original_qualified_name == original)
                return row.linked_qualified_name;
        return std::string{};
    };
    const auto a = linked_name("a", "Item");
    const auto b = linked_name("b", "Item");
    const auto c = linked_name("c", "Item");
    CHECK(!a.empty()); CHECK(!b.empty()); CHECK(!c.empty());
    CHECK(a != b && b != c && a != c && a != "Item");
    CHECK(linked_name("root", "Root.Nested") == "Root.Nested");
    CHECK(linked_name("a", "Item.Inner") == a + ".Inner");
    auto find_declaration=[](const schema::Document& doc,const std::string& name)->const schema::Declaration& {
        auto it=std::find_if(doc.declarations.begin(),doc.declarations.end(),[&](const auto& d){return d.name==name;});
        CHECK(it!=doc.declarations.end());
        return *it;
    };
    const auto& root_decl = find_declaration(linked->document,"Root");
    CHECK(root_decl.fields.size()==4&&root_decl.nested.size()==1);
    CHECK(root_decl.fields[0].type.arguments[0].name == a);
    CHECK(root_decl.fields[1].type.name == b);
    CHECK(root_decl.fields[2].type.name == linked_name("a", "State"));
    CHECK(root_decl.fields[2].default_expression == std::optional<std::string>{"ready"});
    const auto& a_decl = find_declaration(linked->document,a);
    CHECK(a_decl.fields.size()==3);
    CHECK(a_decl.fields[1].type.arguments[0].name == c);
    CHECK(a_decl.fields[2].type.name == a + ".Inner");
    CHECK(root_decl.nested[0].fields[0].type.name == "Item");
    CHECK(root_decl.name=="Root"&&root_decl.fields.size()==4);
    for(std::size_t i=0;i<root_decl.fields.size();++i)CHECK(root_decl.fields[i].ordinal==i);
    for(const auto& row:linked->provenance)CHECK(row.location.line>0&&!row.origin.empty());

    auto layout = schema::layout_document(linked->document);
    CHECK(layout);
    auto cpp = schema::generate_bound_cpp(linked->document, "project::models");
    CHECK(cpp);
    CHECK(cpp->find("struct Item {") != std::string::npos);
    CHECK(cpp->find("std::vector<" + a + ">") != std::string::npos);
    CHECK(cpp->find("enum class " + linked_name("a", "State")) != std::string::npos);

    auto again = schema::link_import_graph(*graph);
    CHECK(again);
    CHECK(find_declaration(again->document,a).name==a);
    auto repeat= schema::generate_bound_cpp(again->document,"project::models");
    CHECK(repeat&&*repeat==*cpp);
    if(argc==2){std::ofstream out(argv[1]);out<<*cpp;out.close();CHECK(out);}
    auto bad = *graph;
    bad.nodes[0].document.declarations[0].fields[0].type.name = "Missing";
    CHECK(!schema::link_import_graph(bad));
    bad = *graph;
    bad.nodes[0].document.declarations.push_back(bad.nodes[0].document.declarations[0]);
    CHECK(!schema::link_import_graph(bad));
    std::cout<<"PASS actual cross-document linker, layout and bound source\n"
             <<"Observed loaded_sources="<<graph->nodes.size()<<" provenance_rows="<<linked->provenance.size()
             <<" root_ordinals="<<root_decl.fields.size()<<" generated_bytes="<<cpp->size()
             <<" deterministic_source=1 distinct_import_names=3 unknown_duplicate_errors=2\n";
}
