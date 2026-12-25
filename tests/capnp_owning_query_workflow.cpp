// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_schema_method_lookup.hpp>
#include <cx/model/capnp_dynamic_list_stream.hpp>
#include <cassert>
#include <iostream>
namespace schema=cx::model::capnp::schema;
namespace dynamic=cx::model::capnp::dynamic;
namespace index=cx::model::capnp::interface_index;
using P=dynamic::PathElement;
int main() {
    std::optional<schema::DeclarationDescription> owner,service;
    std::optional<schema::MethodDescription> inherited;
    std::optional<cx::json::value> selected;
    std::optional<dynamic::DynamicListStream> stream;
    std::size_t wire_bytes=0,visits=0;
    {
        auto document=schema::parse(R"(@0xabcdef1234567890;
          struct Outer @0xabcdef1234567891 {
            items @0 :List(Item);
            struct Item @0xabcdef1234567892 { count @0 :UInt32; }
            interface Base @0xabcdef1234567893 { read @0 (key :Text) -> (value :Text); }
            interface Reader @0xabcdef1234567894 extends(Base) { reset @0 () -> (ok :Bool); }
          })");
        assert(document);
        auto built=schema::build_interface_index(*document,"Outer.Reader");
        assert(built && built->methods().size()==2);
        std::vector<index::Index> indices{*built};
        auto outer=schema::query_declaration(*document,std::vector<std::string>{"Outer"},indices);
        auto by_id=schema::query_declaration(*document,std::uint64_t{0xabcdef1234567891ULL},indices);
        assert(outer && by_id && outer->declaration_path==by_id->declaration_path &&
               outer->children.size()==3 && outer->children[2].interface_methods.size()==2);
        auto reader=schema::query_declaration(*document,std::vector<std::string>{"Outer","Reader"},indices);
        auto reader_id=schema::query_declaration(*document,std::uint64_t{0xabcdef1234567894ULL},indices);
        assert(reader && reader_id && reader->declaration_id==reader_id->declaration_id &&
               reader->interface_methods.size()==2 && reader->declared_interface_methods.size()==1);
        auto method=schema::lookup_method(*document,std::uint64_t{0xabcdef1234567894ULL},"Outer.Base",std::uint16_t{0},indices);
        assert(method && method->method.name=="read" && method->method.parameters.at(0).type.name=="Text");
        auto ambiguous=schema::lookup_method(*document,std::vector<std::string>{"Outer","Reader"},std::uint16_t{0},indices);
        assert(!ambiguous && ambiguous.error()==schema::MethodLookupError::ambiguous_method);
        auto item=schema::query_declaration(*document,std::uint64_t{0xabcdef1234567892ULL});
        assert(item && item->declaration_path==std::vector<std::string>({"Outer","Item"}));
        auto absent=schema::query_declaration(*document,std::vector<std::string>{"Reader"});
        assert(!absent && absent.error()==schema::LookupError::unknown_declaration);
        auto layout=schema::layout_document(*document);
        assert(layout);
        auto json=cx::json::parse(R"({"items":[{"count":7},{"count":9}]})");
        assert(json);
        auto frame=dynamic::encode(*json,*layout,"Outer");
        assert(frame);
        wire_bytes=frame->size();
        auto path=std::vector<P>{std::string("items"),std::size_t(1),std::string("count")};
        dynamic::WireQueryStats stats;
        auto direct=dynamic::query_wire(frame->bytes(),*layout,"Outer",path,{},&stats);
        auto existing=dynamic::decode_path(frame->bytes(),*layout,"Outer",path);
        auto owning=dynamic::query(frame->bytes(),*layout,"Outer",path);
        assert(direct && existing && owning && direct->integer()==9 &&
               existing->integer()==9 && owning->integer()==9 && stats.visited_values==4);
        visits=stats.visited_values;
        path[1]=std::size_t(2);
        auto invalid=dynamic::query_wire(frame->bytes(),*layout,"Outer",path);
        auto existing_invalid=dynamic::query(frame->bytes(),*layout,"Outer",path);
        assert(!invalid && !existing_invalid &&
               invalid.error().code==dynamic::PathErrorCode::out_of_range &&
               invalid.error().element==1 && existing_invalid.error().element==1);
        auto shared=std::make_shared<const schema::LayoutDocument>(std::move(*layout));
        const std::vector<dynamic::ListPathStep> list_path{{std::string("items"),0}};
        stream.emplace(frame->bytes(),shared,"Outer",list_path);
        owner=std::move(*outer);service=std::move(*reader);inherited=std::move(*method);
        selected=std::move(*direct);
    }
    // Document, original index, frame, and caller-owned layout are gone.
    assert(owner && service && inherited && selected && stream);
    assert(owner->children.size()==3 && owner->children[2].path==std::vector<std::string>({"Outer","Reader"}));
    assert(owner->children[2].interface_methods[0].method.name=="read" &&
           service->interface_methods[1].method.name=="reset" &&
           inherited->declaring_interface=="Outer.Base" && inherited->method.results[0].type.name=="Text");
    assert(selected->integer()==9 && stream->size()==2);
    auto first=stream->next();auto second=stream->next();auto end=stream->next();
    assert(first && *first && second && *second && !end && stream->position()==2 &&
           (**first).at("count").integer()==7 && (**second).at("count").integer()==9);
    std::cout<<"PASS Capnp owning declaration/interface and dynamic wire/list stream workflow\n"
             <<"Observed owned_children="<<owner->children.size()<<" resolved_methods="<<service->interface_methods.size()
             <<" declared_methods="<<service->declared_interface_methods.size()<<" wire_bytes="<<wire_bytes
             <<" direct_visits="<<visits<<" streamed_items="<<stream->position()
             <<" stable_path_errors=2 owning_query_results=4\n";
}
