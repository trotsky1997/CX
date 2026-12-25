// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_schema_layout.hpp>
#include <cassert>
#include <bit>
#include <iostream>
using namespace cx::model::capnp::schema;
int main() {
    for (auto bad : {
        "@0xa102030405060708; struct Sample { count @0 :UInt16 = 1 2; }",
        "@0xa102030405060708; struct Sample { count @0 :UInt16 = 1/* comment */2; }"
    }) {
        auto parsed = parse(bad);
        assert(parsed && parsed->declarations[0].fields[0].default_expression == "1 2");
        auto layout = layout_document(*parsed);
        assert(!layout && layout.error().location.offset == parsed->declarations[0].fields[0].location.offset);
    }
    auto valid = parse(R"capnp(@0xa102030405060708;
struct Sample {
  count @0 :UInt16 = 12;
  real @1 :Float64 = 1.25;
  values @2 :List(UInt16) = [1, 2];
}
)capnp");
    assert(valid);
    auto layout = layout_document(*valid);
    assert(layout && layout->structures.size() == 1);
    const auto& fields = layout->structures[0].fields;
    assert(fields[0].default_value.bits == 12);
    assert(fields[1].default_value.bits == std::bit_cast<std::uint64_t>(1.25));
    assert(fields[2].default_value.elements.size() == 2);
    assert(fields[2].default_value.elements[0].bits == 1 && fields[2].default_value.elements[1].bits == 2);
    std::cout << "PASS Capnp retained default expression numeric token boundaries\n";
}
