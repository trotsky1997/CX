// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_model_nested_descriptors.hpp>
#include <cx/model/capnp_dynamic_read.hpp>
#include <cassert>
#include <iostream>
#include <string>

using namespace cx::model::capnp::schema;

int main() {
    NestedDescriptorModel child{"Child", {{"name",0,Type{"Text",{}},{}}}};
    NestedDescriptorModel choice{"Choice", {
        {"label",0,Type{"Text",{}},{},false},
        {"empty",1,Type{"Void",{}},{},true},
        {"child",2,Type{"Child",{}},{},true},
        {"count",3,Type{"UInt32",{}},{},false}
    }};
    constexpr std::uint64_t id=0xabcddcba12345678ULL;
    auto described=describe_nested_descriptor_schema("variant.capnp",id,{child,choice});
    assert(described && described->declarations.size()==2);
    const auto& fields=described->declarations[1].fields;
    assert(fields.size()==4 && !fields[0].union_member && fields[1].union_member &&
           fields[2].union_member && !fields[3].union_member);
    auto source=emit_nested_descriptor_schema("variant.capnp",id,{child,choice});
    assert(source && source->find("union {")!=std::string::npos);
    auto reparsed=parse(*source);
    assert(reparsed && reparsed->declarations[1].fields.size()==4);
    auto layout=layout_document(*described), round=layout_document(*reparsed);
    assert(layout && round);
    auto find_choice=[](const LayoutDocument& doc)->const StructureLayout& {
        for(const auto& item:doc.structures) if(item.name=="Choice") return item;
        assert(false);
        return doc.structures.front();
    };
    const auto& original=find_choice(*layout);
    const auto& emitted=find_choice(*round);
    assert(original.discriminant_bit_offset && original.fields.size()==4);
    assert(!original.fields[0].discriminant && original.fields[1].discriminant==0 &&
           original.fields[2].discriminant==1 && !original.fields[3].discriminant);
    for(std::size_t i=0;i<original.fields.size();++i) {
        assert(original.fields[i].ordinal==emitted.fields[i].ordinal &&
               original.fields[i].discriminant==emitted.fields[i].discriminant);
    }
    assert(original.fields[2].type.kind==WireType::structure &&
           original.fields[2].type.declaration=="Child");
    // Consume the same owning descriptor binding with the real dynamic codec.
    auto binding=bind_nested_descriptor_schema("variant.capnp",id,{child,choice});
    assert(binding && binding->document.file_id==id && binding->layout.file_id==id);
    auto record=cx::json::parse(R"({"label":"first","child":{"name":"nested"},"count":7})");
    assert(record);
    auto encoded=cx::model::capnp::dynamic::encode(*record,binding->layout,"Choice");
    assert(encoded);
    auto decoded=cx::model::capnp::dynamic::decode(encoded->bytes(),binding->layout,"Choice");
    assert(decoded && decoded->at("label").string()=="first" &&
           decoded->at("child").at("name").string()=="nested" && decoded->at("count").integer()==7);
    assert(!decoded->as<cx::json::object>().contains("empty"));
    auto empty_record=cx::json::parse(R"({"label":"second","empty":null,"count":9})");
    assert(empty_record);
    auto empty_encoded=cx::model::capnp::dynamic::encode(*empty_record,binding->layout,"Choice");
    assert(empty_encoded);
    auto empty_decoded=cx::model::capnp::dynamic::decode(empty_encoded->bytes(),binding->layout,"Choice");
    assert(empty_decoded && empty_decoded->at("empty").is<std::nullptr_t>() &&
           empty_decoded->at("count").integer()==9 && !empty_decoded->as<cx::json::object>().contains("child"));
    auto both=cx::json::parse(R"({"label":"conflict","child":{"name":"nested"},"empty":null})");
    assert(both);
    auto conflict=cx::model::capnp::dynamic::encode(*both,binding->layout,"Choice");
    assert(!conflict && conflict.error().code==cx::model::capnp::dynamic::ErrorCode::conflicting_union);
    assert(conflict.error().path.find("empty")!=std::string::npos || conflict.error().path.find("child")!=std::string::npos);
    std::cout << "PASS Capnp owning nested descriptor binding dynamic union roundtrip\n";

    choice.fields[2].union_member=false;
    auto unsupported=describe_nested_descriptor_schema("variant.capnp",id,{child,choice});
    assert(!unsupported && !unsupported.error().errors.empty());
    assert(!bind_nested_descriptor_schema("variant.capnp",id,{child,choice}));
    assert(unsupported.error().errors[0].message.find("at least two anonymous union arms")!=std::string::npos);
    std::cout << "PASS Capnp nested descriptors generate real anonymous union layouts\n";
}
