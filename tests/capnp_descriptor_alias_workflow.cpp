// SPDX-License-Identifier: Apache-2.0
#include <cx/model.hpp>
#include <cx/model/capnp_descriptor_schema_emit.hpp>
#include <cx/model/capnp_model_aliases.hpp>
#include <cassert>
#include <iostream>
namespace schema=cx::model::capnp::schema;
namespace dynamic=cx::model::capnp::dynamic;
namespace wire=cx::model::capnp::impl;
struct Row {
    std::string title;
    std::uint32_t quantity=7;
    std::vector<std::uint16_t> items;
    static constexpr auto cx_fields() {
        return std::tuple{cx::model::field<&Row::title>("title"),
            cx::model::field<&Row::quantity>("quantity"),
            cx::model::field<&Row::items>("items")};
    }
};
int main() {
    constexpr std::uint64_t id=0xabcdef1234567890ULL;
    // Canonical schema has ordinals independent of C++ descriptor iteration.
    auto typed=schema::describe_model_fields<Row>({"Row",id},
        schema::field_model<&Row::title>(2,{"Text",{}},{"name","label"}),
        schema::field_model<&Row::quantity>(0,{"UInt32",{}},{"count"},"7"),
        schema::field_options<&Row::items>(1));
    assert(typed.document && typed.errors.empty() && typed.alias_to_field.size()==3);
    auto text=schema::emit(*typed.document);
    assert(text);
    auto explicit_text=schema::emit_descriptor_schema("Row",id,{
        {"title",2,"Text"},{"items",1,"List",{}, {},{{"UInt16",{}}}},
        {"quantity",0,"UInt32",std::string("7")}
    });
    assert(explicit_text);
    auto parsed=schema::parse(*text);auto explicit_doc=schema::parse(*explicit_text);
    assert(parsed && explicit_doc && parsed->file_id==id && explicit_doc->file_id==id);
    auto layout=schema::layout_document(*parsed);auto other_layout=schema::layout_document(*explicit_doc);
    assert(layout && other_layout);
    const auto& fields=layout->structures.front().fields;
    const auto& other_fields=other_layout->structures.front().fields;
    assert(fields.size()==3 && other_fields.size()==3);
    for(std::size_t i=0;i<3;++i) {
        assert(fields[i].ordinal==i && other_fields[i].ordinal==i &&
               fields[i].name==other_fields[i].name && fields[i].type.kind==other_fields[i].type.kind);
    }
    assert(fields[0].name=="quantity" && fields[0].default_value.bits==7 &&
           fields[1].name=="items" && fields[2].name=="title");
    auto input=cx::json::parse(R"({"label":"owned","items":[3,5]})");
    assert(input);
    auto message=schema::encode_model_with_aliases(*input,typed,"Row");
    assert(message);
    auto result=dynamic::decode(message->bytes(),*other_layout,"Row");
    assert(result && result->at("title").string()=="owned" && result->at("quantity").integer()==7 &&
           result->at("items").as<cx::json::array>().size()==2);
    auto reader=wire::Reader::parse(*message);assert(reader);
    auto record=reader->root().as_struct();assert(record);
    assert(*record->scalar<std::uint32_t>(fields[0].bit_offset)==0 &&
           *record->scalar<std::uint32_t>(fields[0].bit_offset,7)==7);
    auto item_list=record->pointer(fields[1].pointer_index).as_list();
    assert(item_list && item_list->element_size()==wire::ElementSize::two_bytes &&
           item_list->size()==2 && *item_list->scalar<std::uint16_t>(1)==5);
    assert(*record->pointer(fields[2].pointer_index).text()=="owned");
    for(auto bad: {R"({"title":"a","label":"b"})",R"({"name":"a","label":"b"})"}) {
        auto conflict=cx::json::parse(bad);assert(conflict);
        auto rejected=schema::encode_model_with_aliases(*conflict,typed,"Row");
        assert(!rejected && rejected.error().code==dynamic::ErrorCode::duplicate_field &&
               rejected.error().path=="$[\"title\"]");
    }
    auto missing=schema::describe_model_fields<Row>({"Row",id},
        schema::field_options<&Row::title>(0),schema::field_options<&Row::quantity>(0));
    assert(!missing.document && missing.errors.size()>=2);
    std::cout<<"PASS Capnp descriptor schema emission and alias dynamic encoding workflow\n"
             <<"Observed schema_fields="<<fields.size()<<" alias_names="<<typed.alias_to_field.size()
             <<" wire_bytes="<<message->size()<<" native_list_items="<<item_list->size()
             <<" duplicate_input_errors=2 descriptor_errors="<<missing.errors.size()<<" default_value=7\n";
}
