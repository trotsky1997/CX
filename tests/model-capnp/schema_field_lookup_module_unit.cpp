// SPDX-License-Identifier: Apache-2.0
#include <array>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
import cx.model.capnp.schema;

namespace schema=cx::model::capnp::schema;
static void require(bool condition,const char* reason) {
    if(!condition)throw std::runtime_error(reason);
}
int main() {
    const std::string source=R"(@0xabcdef1234567890;
annotation label @0xabcdef1234567891 (field) :Text;
struct Outer {
  struct Item @0xabcdef1234567892 {
    text @0 :Text = "default" $label("own");
    values @1 :List(UInt16);
  }
}
struct Other { struct Item { text @0 :UInt64; } }
enum State { idle @0; active @1; }
)";
    auto owned=[&] {
        auto document=schema::parse(source);require(bool(document),"public module parsed source");
        schema::DeclarationIdentity path=std::vector<std::string>{"Outer","Item"};
        schema::DeclarationIdentity id=std::uint64_t{0xabcdef1234567892ULL};
        schema::FieldIdentity by_name=std::string("text"),by_ordinal=std::uint16_t{0};
        auto pn=schema::lookup_field(*document,path,by_name);
        auto po=schema::lookup_field(*document,path,by_ordinal);
        auto in=schema::lookup_field(*document,id,by_name);
        auto io=schema::lookup_field(*document,id,by_ordinal);
        require(pn&&po&&in&&io,"all four exact lookup forms");
        std::array<schema::FieldDescription,4> results{std::move(*pn),std::move(*po),std::move(*in),std::move(*io)};
        auto other=schema::lookup_field(*document,std::vector<std::string>{"Other","Item"},by_name);
        require(other&&other->field.type.name=="UInt64","exact nested paths do not conflate");
        auto missing_decl=schema::lookup_field(*document,std::vector<std::string>{"Item"},by_ordinal);
        auto missing_field=schema::lookup_field(*document,path,std::string("absent"));
        auto enum_field=schema::lookup_field(*document,std::vector<std::string>{"State"},by_ordinal);
        require(!missing_decl&&missing_decl.error()==schema::LookupError::unknown_declaration,"missing declaration");
        require(!missing_field&&missing_field.error()==schema::LookupError::unknown_field,"missing field");
        require(!enum_field&&enum_field.error()==schema::LookupError::not_a_structure,"non-struct lookup");
        return results;
    }(); // Module return values own data after the parsed document dies.
    for(const auto& result:owned){
        require(result.declaration_path==std::vector<std::string>{"Outer","Item"}&&result.declaration_id==0xabcdef1234567892ULL,"owned declaration identity");
        require(result.field.name=="text"&&result.field.ordinal==0&&result.field.type.name=="Text","owned field identity");
        require(result.field.default_expression=="\"default\""&&result.field.annotations.size()==1&&result.field.annotations[0].expression=="\"own\"","owned metadata");
        require(result.field.location.offset==source.find("text @0 :Text"),"source offset");
    }
    std::cout<<"PASS public cx.model.capnp.schema owning field lookup module\n"
             <<"Observed exact_lookup_forms="<<owned.size()<<" owned_field="<<owned[0].field.name
             <<" source_offset="<<owned[0].field.location.offset
             <<" default_expression="<<*owned[0].field.default_expression<<" missing_errors=3 owned_after_document=4\n";
}
