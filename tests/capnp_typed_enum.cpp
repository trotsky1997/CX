// SPDX-License-Identifier: Apache-2.0
#include <cx/model.hpp>
#include <cx/model/capnp_model_aliases.hpp>
#include <cassert>
#include <iostream>
namespace schema=cx::model::capnp::schema;
namespace wire=cx::model::capnp::impl;
namespace dynamic=cx::model::capnp::dynamic;
struct Entry {
    std::string state;
    std::vector<std::string> history;
    static constexpr auto cx_fields() {
        return std::tuple{cx::model::field<&Entry::state>("state"),cx::model::field<&Entry::history>("history")};
    }
};
struct OptionalEntry {
    std::optional<std::string> state;
    static constexpr auto cx_fields() {
        return std::tuple{cx::model::field<&OptionalEntry::state>("state")};
    }
};
int main() {
    constexpr std::uint64_t id=0xabcdef1234567890ULL;
    auto root=schema::describe_model_fields<Entry>({"Entry",id},
        schema::field_model<&Entry::state>(0,{"State",{}}),
        schema::field_model<&Entry::history>(1,{"List",{{"State",{}}}}));
    schema::Declaration states;
    states.kind=schema::Kind::enumeration; states.name="State";
    states.enumerators={{"idle",0},{"busy",1},{"done",2}};
    auto binding=schema::bind_model_descriptions(root,{}, {states});
    assert(binding && binding->layout.enumerations.size()==1);
    auto optional=schema::describe_model_fields<OptionalEntry>({"OptionalEntry",id},
        schema::field_model<&OptionalEntry::state>(0,{"State",{}}));
    auto rejected_binding=schema::bind_model_descriptions(optional,{}, {states});
    assert(!rejected_binding && rejected_binding.error().size()==1 &&
           rejected_binding.error()[0].field=="state");
    auto output=schema::encode_typed_model(Entry{"busy",{"idle","done"}},*binding);
    assert(output);
    auto decoded=schema::decode_typed_model<Entry>(output->bytes(),*binding);
    assert(decoded && decoded->state=="busy" && decoded->history==std::vector<std::string>({"idle","done"}));
    auto reader=wire::Reader::parse(*output);
    assert(reader);
    auto record=reader->root().as_struct();
    assert(record && *record->scalar<std::uint16_t>(0)==1);
    auto list=record->pointer(0).as_list();
    assert(list && list->element_size()==wire::ElementSize::two_bytes && list->size()==2);
    assert(*list->scalar<std::uint16_t>(0)==0 && *list->scalar<std::uint16_t>(1)==2);
    auto invalid=schema::encode_typed_model(Entry{"missing",{}},*binding);
    assert(!invalid && std::holds_alternative<dynamic::Error>(invalid.error()));
    const auto& error=std::get<dynamic::Error>(invalid.error());
    assert(error.code==dynamic::ErrorCode::unknown_enum && error.path=="$[\"state\"]");
    std::cout<<"PASS Capnp same-file typed named enum labels and ordinal wire instrumentation\n"
             <<"Observed wire_bytes="<<output->bytes().size()<<" scalar_ordinal=1 list_ordinals=2 unknown_enum_errors=1 nullable_binding_errors=1\n";
}
