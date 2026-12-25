// SPDX-License-Identifier: Apache-2.0
#include <array>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <tuple>
#include <utility>
#include <vector>
import cx.model.capnp.schema;

namespace schema=cx::model::capnp::schema;
namespace dynamic=cx::model::capnp::dynamic;
namespace wire=cx::model::capnp;
static void require(bool condition,const char* reason){
    if(!condition)throw std::runtime_error(reason);
}
int main(){
    const std::string source=R"(@0xabcdef1234567890;
enum Mode @0xabcdef1234567891 { idle @0; busy @1; }
struct Child { value @0 :UInt32 = 7; }
struct Root {
  child @0 :Child = (value = 9);
  mode @1 :Mode = busy;
  title @2 :Text;
  union { text @3 :Text = "initial"; number @4 :UInt32 = 99; }
}
)";
    auto [layout,owned_enum,owned_member]=[&] {
        auto doc=schema::parse(source);require(bool(doc),"public schema source");
        schema::DeclarationIdentity path=std::vector<std::string>{"Mode"};
        schema::DeclarationIdentity id=std::uint64_t{0xabcdef1234567891ULL};
        auto by_path=schema::lookup_enum(*doc,path),by_id=schema::lookup_enum(*doc,id);
        auto by_name=schema::lookup_enumerator(*doc,path,std::string("busy"));
        auto by_ordinal=schema::lookup_enumerator(*doc,id,std::uint16_t{1});
        require(by_path&&by_id&&by_name&&by_ordinal,"enum and enumerator path/id");
        require(by_path->name==by_id->name&&by_name->enumerator.name==by_ordinal->enumerator.name,"exact enum identities");
        auto compiled=schema::layout_document(*doc);require(bool(compiled),"actual parsed native layout");
        return std::tuple{std::move(*compiled),std::move(*by_id),std::move(*by_ordinal)};
    }();
    require(owned_enum.name=="Mode"&&owned_enum.enumerators.size()==2&&owned_member.enumerator.name=="busy"&&owned_member.enumerator.ordinal==1,"owned enum source results");
    auto nested=schema::query_default(layout,"Root",{"child","value"});
    auto active=schema::query_default(layout,"Root",{"text"});
    auto inactive=schema::query_default(layout,"Root",{"number"});
    require(nested&&nested->integer()==9&&active&&active->string()=="initial","compiled default values");
    require(!inactive&&inactive.error().code==schema::DefaultQueryErrorCode::inactive_union_field,"inactive union default");
    schema::DefaultQueryOptions policy;policy.union_policy=schema::UnionDefaultPolicy::reject_union;
    auto rejected=schema::query_default(layout,"Root",{"text"},policy);
    require(!rejected&&rejected.error().code==schema::DefaultQueryErrorCode::union_field_disallowed,"explicit union policy");
    const schema::StructureLayout* root_layout=nullptr;
    for(const auto& entry:layout.structures)if(entry.name=="Root")root_layout=&entry;
    require(root_layout&&root_layout->discriminant_bit_offset,"root layout");
    const schema::FieldLayout* title=nullptr;
    for(const auto& entry:root_layout->fields)if(entry.name=="title")title=&entry;
    require(title!=nullptr,"title metadata");
    wire::Builder builder;
    auto root=builder.root().init_struct(root_layout->sections);require(bool(root),"build ordinary frame");
    auto pointer=root->pointer(title->pointer_index);require(pointer&&pointer->set_text("owned"),"write title");
    auto original=builder.finish();require(bool(original),"owning original frame");
    auto original_reader=wire::Reader::parse(*original);require(bool(original_reader),"original reader");
    auto before=original_reader->root().as_struct();require(bool(before),"original struct");
    require(before->scalar<std::uint16_t>(*root_layout->discriminant_bit_offset).value()==0,"original union tag");
    using Json=std::remove_cvref_t<decltype(*nested)>; // owning JSON type returned by actual public API.
    const std::array<dynamic::PathElement,0> root_path{};
    auto patched=dynamic::patch_union(original->bytes(),layout,"Root",root_path,"number",Json(std::int64_t{55}));
    require(bool(patched),"explicit alternative patch");
    auto reader=wire::Reader::parse(*patched);require(bool(reader),"patched reader");
    auto result=reader->root().as_struct();require(bool(result),"patched struct");
    require(result->scalar<std::uint16_t>(*root_layout->discriminant_bit_offset).value()==1,"real changed union tag");
    require(before->scalar<std::uint16_t>(*root_layout->discriminant_bit_offset).value()==0,"original remains unchanged");
    const std::array<dynamic::PathElement,1> number_path{std::string("number")},title_path{std::string("title")};
    auto number=dynamic::query(patched->bytes(),layout,"Root",number_path);
    auto retained=dynamic::query(patched->bytes(),layout,"Root",title_path);
    require(number&&number->integer()==55&&retained&&retained->string()=="owned","patched value and unchanged title");
    std::cout<<"PASS public schema enum/default/union patch module workflow\n"
             <<"Observed enum_ordinal="<<owned_member.enumerator.ordinal<<" nested_default="<<nested->integer()
             <<" default_errors=2 initial_tag=0 final_tag=1 patched_value="<<number->integer()
             <<" retained_title="<<retained->string()<<" original_bytes="<<original->size()<<" patched_bytes="<<patched->size()<<"\n";
}
