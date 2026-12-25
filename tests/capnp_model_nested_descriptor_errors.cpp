// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_model_nested_descriptors.hpp>
#include <cassert>
#include <iostream>
#include <string_view>

using namespace cx::model::capnp::schema;

int main() {
    constexpr std::uint64_t id=0xabcddcba12345678ULL;
    NestedDescriptorModel invalid{"Model", {
        {"dup",0,Type{"UInt16",{}},{}},
        {"dup",1,Type{"Unknown",{}},{}},
        {"bad-name",1,Type{"List",{}},{}},
        {"far",7,Type{"Bool",{}},{}}
    }};
    auto rejected=bind_nested_descriptor_schema("model.capnp",id,{invalid});
    assert(!rejected && rejected.error().errors.size()==6);
    const auto& errors=rejected.error().errors;
    const std::string_view expected[]={
        "model.capnp: Model.dup: duplicate field name",
        "model.capnp: Model.dup: unknown nested type: Unknown",
        "model.capnp: Model.bad-name: invalid field name",
        "model.capnp: Model.bad-name: duplicate field ordinal 1",
        "model.capnp: Model.bad-name: List type requires exactly one element type",
        "model.capnp: Model.far: field ordinal outside consecutive range starting at zero: 7"
    };
    for(std::size_t i=0;i<errors.size();++i) assert(errors[i].message==expected[i]);
    // Source descriptor order is not ordinal order: a valid model still compiles.
    NestedDescriptorModel valid{"Model", {
        {"later",1,Type{"Text",{}},{}},
        {"first",0,Type{"UInt16",{}},{}}
    }};
    auto binding=bind_nested_descriptor_schema("model.capnp",id,{valid});
    assert(binding && binding->layout.structures.size()==1);
    const auto& fields=binding->layout.structures[0].fields;
    assert(fields.size()==2 && fields[0].ordinal==0 && fields[0].name=="first" &&
           fields[1].ordinal==1 && fields[1].name=="later");
    std::cout << "PASS Capnp nested descriptor binding aggregates qualified field errors\n";
}
