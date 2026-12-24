// SPDX-License-Identifier: Apache-2.0
#include "unit.hpp"
#include <cx/model/capnp_schema_layout.hpp>
#include <string_view>
namespace schema=cx::model::capnp::schema;
const schema::StructureLayout& structure(const schema::LayoutDocument& document,std::string_view name){
    for(const auto& value:document.structures)if(value.name==name)return value;
    CHECK(false);return document.structures.front();
}
const schema::FieldLayout& field(const schema::StructureLayout& document,std::string_view name){
    for(const auto& value:document.fields)if(value.name==name)return value;
    CHECK(false);return document.fields.front();
}
schema::LayoutDocument layout(std::string_view text){auto ast=schema::parse(text);CHECK(ast);auto result=schema::layout_document(*ast);CHECK(result);return std::move(*result);}
int main(){
    const auto ordinary=layout(R"(@0xa102030405060708;
      struct Mixed {
        tail @6 :Bool;
        small @2 :UInt8;
        text @5 :Text;
        first @0 :Bool;
        wide @1 :UInt64;
        half @3 :UInt16;
        count @4 :UInt32;
      }
    )");
    const auto& mixed=structure(ordinary,"Mixed");
    CHECK(mixed.sections.data_words==2);CHECK(mixed.sections.pointer_count==1);
    CHECK(field(mixed,"first").bit_offset==0);CHECK(field(mixed,"wide").bit_offset==64);
    CHECK(field(mixed,"small").bit_offset==8);CHECK(field(mixed,"half").bit_offset==16);
    CHECK(field(mixed,"count").bit_offset==32);CHECK(field(mixed,"tail").bit_offset==1);
    CHECK(field(mixed,"text").pointer_index==0);CHECK(mixed.fields[0].ordinal==0);CHECK(mixed.fields[6].ordinal==6);
    const auto holes=layout(R"(@0xa102030405060708;
      struct Holes { a @0 :UInt8; b @1 :UInt16; c @2 :UInt8; d @3 :Bool; }
      struct Pointers { a @0 :Text; b @1 :Data; c @2 :List(UInt32); d @3 :Void; }
    )");
    const auto& h=structure(holes,"Holes");CHECK(h.sections.data_words==1);
    CHECK(field(h,"a").bit_offset==0);CHECK(field(h,"b").bit_offset==16);CHECK(field(h,"c").bit_offset==8);CHECK(field(h,"d").bit_offset==32);
    const auto& pointers=structure(holes,"Pointers");CHECK(pointers.sections.data_words==0);CHECK(pointers.sections.pointer_count==3);
    CHECK(field(pointers,"a").pointer_index==0);CHECK(field(pointers,"b").pointer_index==1);CHECK(field(pointers,"c").pointer_index==2);
    CHECK(field(pointers,"d").storage==schema::FieldStorage::none);
    // Later additions consume padding and leave all earlier field locations fixed.
    const auto old=layout(R"(@0xa102030405060708; struct Mixed { first @0 :Bool; wide @1 :UInt64; })");
    CHECK(field(structure(old,"Mixed"),"first").bit_offset==field(mixed,"first").bit_offset);
    CHECK(field(structure(old,"Mixed"),"wide").bit_offset==field(mixed,"wide").bit_offset);
    // The discriminant is allocated when the second arm is introduced in ordinal order.
    const auto unions=layout(R"(@0xa102030405060708;
      struct Choice { header @0 :Bool; union { none @1 :Void; count @2 :UInt32; name @3 :Text; } tail @4 :UInt8; }
      struct Expand { union { byte @0 :UInt8; half @1 :UInt16; word @2 :UInt32; } }
      struct PointerChoice { first @0 :Text; union { data @1 :Data; text @3 :Text; } middle @2 :UInt8; last @4 :List(Void); }
    )");
    const auto& choice=structure(unions,"Choice");CHECK(choice.sections.data_words==1);CHECK(choice.sections.pointer_count==1);
    CHECK(choice.discriminant_bit_offset==16);CHECK(field(choice,"count").bit_offset==32);CHECK(field(choice,"tail").bit_offset==8);
    CHECK(field(choice,"none").discriminant==0);CHECK(field(choice,"count").discriminant==1);CHECK(field(choice,"name").discriminant==2);
    const auto& expand=structure(unions,"Expand");CHECK(expand.discriminant_bit_offset==16);
    CHECK(field(expand,"byte").bit_offset==0);CHECK(field(expand,"half").bit_offset==0);CHECK(field(expand,"word").bit_offset==32);
    const auto& pc=structure(unions,"PointerChoice");CHECK(pc.sections.pointer_count==3);CHECK(pc.discriminant_bit_offset==16);
    CHECK(field(pc,"data").pointer_index==1);CHECK(field(pc,"text").pointer_index==1);CHECK(field(pc,"last").pointer_index==2);
    const auto nested=layout(R"(@0xa102030405060708;
      struct Outer { item @0 :Inner; all @1 :List(Inner); struct Inner { mode @0 :Mode = second; enum Mode { first @0; second @1; } } }
    )");
    const auto& outer=structure(nested,"Outer");CHECK(field(outer,"item").type.declaration=="Outer.Inner");
    CHECK(field(outer,"all").type.arguments[0].declaration=="Outer.Inner");
    const auto& inner=structure(nested,"Outer.Inner");CHECK(field(inner,"mode").type.kind==schema::WireType::enumeration);CHECK(field(inner,"mode").type.data_bits()==16);
    CHECK(field(inner,"mode").default_value.bits==1);
    const auto defaults=layout(R"(@0xa102030405060708;
      enum State { off @0; on @1; }
      struct Child { name @0 :Text; age @1 :UInt8; }
      struct Defaults {
        small @0 :Int8 = -128;
        signed @1 :Int64 = -9223372036854775808;
        full @2 :UInt64 = 0xffffffffffffffff;
        zero @3 :Float64 = -0.0;
        title @4 :Text = "\u00e9\0";
        bytes @5 :Data = 0x"00 ff 7e";
        items @6 :List(List(UInt16)) = [[1, 2], []];
        child @7 :Child = (name = "Ada", age = 9);
        state @8 :State = on;
      }
    )");
    const auto& values=structure(defaults,"Defaults");
    CHECK(field(values,"small").default_value.bits==0x80);CHECK(field(values,"signed").default_value.bits==0x8000000000000000ull);
    CHECK(field(values,"full").default_value.bits==0xffffffffffffffffull);CHECK(field(values,"zero").default_value.bits==0x8000000000000000ull);
    CHECK(field(values,"title").default_value.text==std::string("\xc3\xa9\0",3));
    CHECK(field(values,"bytes").default_value.text==std::string("\0\xff\x7e",3));
    CHECK(field(values,"items").default_value.elements.size()==2);CHECK(field(values,"items").default_value.elements[0].elements[1].bits==2);
    CHECK(field(values,"child").default_value.names[0]=="name");CHECK(field(values,"child").default_value.elements[1].bits==9);
    CHECK(field(values,"state").default_value.bits==1);
    const auto errors=std::array{
      R"(@0xa102030405060708; struct Gap { a @1 :UInt8; })",
      R"(@0xa102030405060708; struct Unknown { a @0 :AnyPointer; })",
      R"(@0xa102030405060708; struct Overflow { a @0 :Int8 = 128; })",
      R"(@0xa102030405060708; struct Negative { a @0 :UInt64 = -1; })",
      R"(@0xa102030405060708; struct Bad { a @0 :Float32 = inf; })",
      R"(@0xa102030405060708; struct Bad { a @0 :Data = 0x"f"; })",
      R"(@0xa102030405060708; struct Bad { a @0 :Text = "\uD800"; })",
      R"(@0xa102030405060708; enum E { a @0; } struct Bad { a @0 :E = missing; })",
      R"(@0xa102030405060708; using Other = import "other.capnp"; struct Bad { a @0 :Text; })"
    };
    for(auto source:errors){auto parsed=schema::parse(source);if(!parsed){CHECK(!parsed.error().message.empty());continue;}auto result=schema::layout_document(*parsed);CHECK(!result);CHECK(!result.error().message.empty());}
    auto input=schema::parse(R"(@0xa102030405060708; struct Tiny { a @0 :UInt8; b @1 :UInt8; })");CHECK(input);
    schema::LayoutOptions limits;limits.max_fields=1;CHECK(!schema::layout_document(*input,limits));
    auto gap=*input;gap.declarations[0].fields[0].ordinal=3;CHECK(!schema::layout_document(gap));
    auto missing=*input;missing.file_id=0;CHECK(!schema::layout_document(missing));

    auto literal=schema::parse(R"(@0xa102030405060708; struct Defaults { values @0 :List(UInt8) = [1,2]; })");CHECK(literal);
    schema::LayoutOptions values_limit;values_limit.max_default_values=2;CHECK(!schema::layout_document(*literal,values_limit));
}
