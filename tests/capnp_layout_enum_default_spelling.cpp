// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_schema_layout.hpp>
#include <cassert>
#include <iostream>
using namespace cx::model::capnp::schema;
int main() {
    constexpr std::string_view source = R"capnp(@0xa102030405060708;
struct Outer { enum Mode { off @0; on @1; } }
struct Child { state @0 :Outer.Mode; }
struct Root {
  first @0 :Outer.Mode = Outer . Mode . on;
  choices @1 :List(Outer.Mode) = [Outer /* nested */ . Mode . off, Outer . Mode . on];
  child @2 :Child = (state = Outer . Mode . on);
  bare @3 :Outer.Mode = off;
}
)capnp";
    auto parsed = parse(source);
    assert(parsed);
    auto layout = layout_document(*parsed);
    assert(layout);
    const auto* root = [&]() -> const StructureLayout* {
        for (const auto& s : layout->structures) if (s.name == "Root") return &s;
        return nullptr;
    }();
    assert(root && root->fields.size() == 4);
    assert(root->fields[0].default_value.bits == 1 && root->fields[0].default_value.text == "on");
    const auto& list = root->fields[1].default_value.elements;
    assert(list.size() == 2 && list[0].bits == 0 && list[1].bits == 1);
    const auto& child = root->fields[2].default_value;
    assert(child.names.size() == 1 && child.names[0] == "state" && child.elements[0].bits == 1);
    assert(root->fields[3].default_value.bits == 0);
    for (auto bad : {
        "@0xa102030405060708; enum Mode { off @0; on @1; } struct Root { m @0 :Mode = Mode . . on; }",
        "@0xa102030405060708; enum Mode { off @0; on @1; } enum Other { on @0; } struct Root { m @0 :Mode = Other . on; }",
        "@0xa102030405060708; enum Mode { off @0; on @1; } struct Root { m @0 :Mode = o n; }"
    }) {
        auto document = parse(bad);
        assert(document && !layout_document(*document));
    }
    std::cout << "PASS Capnp enum layout defaults qualified spelling and nested values\n";
}
