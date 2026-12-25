// SPDX-License-Identifier: Apache-2.0
#include <array>
#include <cstdint>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <type_traits>
#include <utility>
import cx.model.capnp.schema;

namespace schema=cx::model::capnp::schema;
namespace dynamic=cx::model::capnp::dynamic;
namespace wire=cx::model::capnp;
static void require(bool value,const char* reason){if(!value)throw std::runtime_error(reason);}
static const schema::StructureLayout& structure(const schema::LayoutDocument& layout,const char* name){
    for(const auto& item:layout.structures)if(item.name==name)return item;
    throw std::runtime_error("missing layout structure");
}
static const schema::FieldLayout& field(const schema::StructureLayout& layout,const char* name){
    for(const auto& item:layout.fields)if(item.name==name)return item;
    throw std::runtime_error("missing layout field");
}
int main(){
    auto before=schema::parse(R"(@0xabcdef1234567890;
struct Root { value @0 :UInt32 = 7; union { items @1 :List(UInt32) = [7,8]; empty @2 :Void; } })");
    auto after=schema::parse(R"(@0xabcdef1234567890;
struct Root { value @0 :UInt32 = 9; union { items @1 :List(UInt32) = [7,8]; empty @2 :Void; } })");
    require(before&&after,"real before/after schema");
    auto old=schema::layout_document(*before),newer=schema::layout_document(*after);
    require(old&&newer,"real compiled native layouts");
    auto plan=schema::plan_field_evolution(*old,*newer,*before,*after);
    require(!plan.wire_preservation_known,"default change not byte preservation");
    const auto& changed=plan.structures.front().fields.front();
    require(changed.status==schema::FieldPlanStatus::default_changed&&changed.requires_reencode&&changed.old_default.bits==7&&changed.new_default.bits==9,"actual default evolution plan");
    auto shared=std::make_shared<const schema::LayoutDocument>(std::move(*old));
    const auto& old_root=structure(*shared,"Root");
    const auto& items=field(old_root,"items");
    const std::array<dynamic::ListPathStep,1> path{{{std::string("items"),items.pointer_index}}};
    wire::Builder builder;auto root=builder.root().init_struct(old_root.sections);
    require(bool(root),"build ordinary root with schema defaults");
    auto original=builder.finish();require(bool(original),"owning original frame");
    auto stream=[&]{
        auto image=original->clone();
        return dynamic::DynamicListStream(image.bytes(),shared,"Root",path);
    }(); // cursor owns frame after input bytes leave scope.
    std::stop_source stop;stop.request_stop();bool stopped=false;
    try{(void)stream.next(stop.get_token());}catch(const dynamic::ListStreamCancelled&){stopped=true;}
    require(stopped&&stream.position()==0,"cancellation without consumption");
    auto first=stream.next(),second=stream.next();
    require(first&&*first&&second&&*second&&(**first).integer()==7&&(**second).integer()==8&&!stream.next(),"native default list values");
    auto wire_original=wire::Reader::parse(*original);require(bool(wire_original),"original Reader");
    auto object=wire_original->root().as_struct();require(bool(object),"original root reader");
    const auto& scalar=field(old_root,"value");
    require(object->scalar<std::uint32_t>(scalar.bit_offset).value()==0,"raw default before migration");
    const std::array<dynamic::PathElement,1> value_path{std::string("value")};
    auto old_value=dynamic::decode_path(original->bytes(),*shared,"Root",value_path);
    require(old_value&&old_value->integer()==7,"actual direct path");
    auto model=dynamic::decode(original->bytes(),*shared,"Root");require(bool(model),"old owning decoded model");
    auto migrated=dynamic::encode(*model,*newer,"Root");require(bool(migrated),"explicit reencode with changed default");
    auto new_value=dynamic::decode_path(migrated->bytes(),*newer,"Root",value_path);
    require(new_value&&new_value->integer()==7,"logical value preserved by explicit reencode");
    auto migrated_reader=wire::Reader::parse(*migrated);require(bool(migrated_reader),"reencoded Reader");
    auto migrated_root=migrated_reader->root().as_struct();require(bool(migrated_root),"reencoded root");
    require(migrated_root->scalar<std::uint32_t>(field(structure(*newer,"Root"),"value").bit_offset).value()==(7U^9U),"actual changed XOR");
    require(object->scalar<std::uint32_t>(scalar.bit_offset).value()==0,"original untouched");
    const std::array<dynamic::PathElement,0> root_path{};
    auto inactive=dynamic::patch_union(original->bytes(),*shared,"Root",root_path,"empty",std::remove_cvref_t<decltype(*model)>(nullptr));
    require(bool(inactive),"normal inactive list selection");
    bool inactive_rejected=false;
    try {dynamic::DynamicListStream bad(inactive->bytes(),shared,"Root",path);}
    catch(const std::runtime_error&){inactive_rejected=true;}
    require(inactive_rejected,"inactive arm rejects cursor");
    auto composite_doc=schema::parse("@0xabcdef1234567892; struct ListRoot { items @0 :List(Item); } struct Item { value @0 :UInt32; label @1 :Text; }");
    require(bool(composite_doc),"composite source");
    auto composite_layout=schema::layout_document(*composite_doc);
    require(bool(composite_layout),"composite layout");
    auto owned_composite=std::make_shared<const schema::LayoutDocument>(std::move(*composite_layout));
    const auto& holder=structure(*owned_composite,"ListRoot");
    const auto& item=structure(*owned_composite,"Item");
    const auto slot=field(holder,"items").pointer_index;
    wire::Builder list_builder;auto holder_value=list_builder.root().init_struct(holder.sections);
    require(bool(holder_value),"composite holder");
    auto pointer=holder_value->pointer(slot);require(bool(pointer),"compiled pointer slot");
    auto list=pointer->init_struct_list(item.sections,1);require(bool(list),"composite list");
    auto row=list->structure(0);require(bool(row),"row");
    require(bool(row->set_scalar<std::uint32_t>(field(item,"value").bit_offset,11)),"composite native value");
    auto label=row->pointer(field(item,"label").pointer_index);require(label&&label->set_text("row"),"composite label");
    auto list_image=list_builder.finish();require(bool(list_image),"valid composite image");
    const std::array<dynamic::ListPathStep,1> list_path{{{std::string("items"),slot}}};
    dynamic::DynamicListStream limited(list_image->bytes(),owned_composite,"ListRoot",list_path,{}, {1,64});
    auto limited_element=limited.next();
    require(limited_element&&!*limited_element&&limited_element->error().code==dynamic::ErrorCode::limit&&limited.position()==1&&!limited.next(),"per-element native budget");
    std::cout<<"PASS public schema ListStream and field evolution module workflow\n"
             <<"Observed default_list_values=7,8 old_value=7 new_value=7 raw_xor_before=0 raw_xor_after=14"
             <<" stop_without_consuming=1 inactive_arm=1 element_budget_error=1 reencode_required=1"
             <<" original_bytes="<<original->size()<<" reencoded_bytes="<<migrated->size()<<"\n";
}
