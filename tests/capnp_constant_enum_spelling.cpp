// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_schema_constants.hpp>
#include <cassert>
#include <iostream>
using namespace cx::model::capnp::schema;
int main() {
    constexpr std::string_view source = R"capnp(@0xabcdef0123456789;
struct Outer {
  enum Mode { disabled @0; enabled @1; }
}
const first :Outer.Mode = Outer . Mode . enabled;
const second :Outer.Mode = Outer /* qualified */ . Mode . disabled;
const simple :Outer.Mode = enabled;
const wrong :Outer.Mode = Outer . Missing . enabled;
const malformed :Outer.Mode = Outer . . enabled;
const split :Outer.Mode = ena /* separate tokens */ bled;
)capnp";
    auto parsed = parse_constants(source);
    assert(parsed && parsed->constants.size() == 6);
    assert(parsed->constants[0].source_value == "Outer . Mode . enabled");
    assert(parsed->constants[1].source_value == "Outer /* qualified */ . Mode . disabled");
    const auto location = parsed->constants[0].value_location;
    assert(source.substr(location.offset, 5) == "Outer");
    auto layout = layout_document(parsed->schema);
    assert(layout);
    auto first = resolve_constant(parsed->constants[0], *layout);
    auto second = resolve_constant(parsed->constants[1], *layout);
    auto simple = resolve_constant(parsed->constants[2], *layout);
    assert(first && first->kind == WireType::enumeration && first->bits == 1 && first->enum_name == "enabled");
    assert(second && second->bits == 0 && second->enum_name == "disabled");
    assert(simple && simple->bits == 1);
    for (std::size_t i = 3; i < parsed->constants.size(); ++i) {
        auto invalid = resolve_constant(parsed->constants[i], *layout);
        assert(!invalid && invalid.error().code == ConstantErrorCode::invalid_value);
        assert(invalid.error().location.offset == parsed->constants[i].value_location.offset);
    }
    std::cout << "PASS Capnp qualified enum constant spelling and source retention\n";
}
