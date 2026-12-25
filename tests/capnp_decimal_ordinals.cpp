// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_schema_layout.hpp>
#include <cassert>
#include <iostream>
using namespace cx::model::capnp::schema;
int main() {
    auto parsed = parse(R"capnp(@0xa102030405060708;
struct Sample @0xa102030405060709 { eight @08 :UInt16; twelve @012 :UInt16; }
enum Mode { eight @08; twelve @012; }
interface Service { eight @08 () -> (); twelve @012 () -> (); }
)capnp");
    assert(parsed && parsed->file_id == 0xa102030405060708ULL);
    assert(parsed->declarations[0].id == 0xa102030405060709ULL);
    const auto& fields = parsed->declarations[0].fields;
    assert(fields[0].ordinal == 8 && fields[1].ordinal == 12);
    const auto& values = parsed->declarations[1].enumerators;
    assert(values[0].ordinal == 8 && values[1].ordinal == 12);
    const auto& methods = parsed->declarations[2].interface_methods;
    assert(methods[0].ordinal == 8 && methods[1].ordinal == 12);
    for (auto bad : {
        "@0xa102030405060708; struct S { a @0x0 :UInt8; }",
        "@0xa102030405060708; enum E { a @0x0; }",
        "@0xa102030405060708; interface I { a @0x0 () -> (); }"
    }) {
        auto invalid = parse(bad);
        assert(!invalid && invalid.error().message == "invalid decimal ordinal");
    }
    auto duplicate = parse("@0xa102030405060708; struct S { a @08 :UInt8; b @8 :UInt8; }");
    assert(!duplicate);
    auto overflow = parse("@0xa102030405060708; struct S { a @65536 :UInt8; }");
    assert(!overflow);
    auto valid = parse("@0xa102030405060708; struct S { a @00 :UInt8; b @01 :UInt8; c @02 :UInt8; }");
    assert(valid);
    auto layout = layout_document(*valid);
    assert(layout && layout->structures[0].fields.size() == 3);
    assert(layout->structures[0].fields[2].ordinal == 2);
    std::cout << "PASS Capnp decimal field, enumerator and method ordinals without octal interpretation\n";
}
