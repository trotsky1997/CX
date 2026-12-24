#include "support/cx/model/capnp_interface.hpp"

#include <cassert>
#include <string_view>

using cx::model::capnp::interface_model::parse;

int main() {
    constexpr std::string_view valid = R"CAPNP(@0xded1c0ffee123456;
interface Service extends (common::Base, local::Parent) {
  fetch @0 (key :Text, flags :List(UInt16)) -> (value :Data, found :Bool);
  reset @1 () -> ();
})CAPNP";
    auto parsed = parse(valid);
    assert(parsed);
    assert(parsed->file_id == 0xded1c0ffee123456ULL);
    assert(parsed->declaration.name == "Service");
    assert(parsed->declaration.extends.size() == 2);
    assert(parsed->declaration.extends[0] == "common::Base");
    assert(parsed->declaration.methods.size() == 2);
    assert(parsed->declaration.methods[0].ordinal == 0);
    assert(parsed->declaration.methods[0].parameters[1].type.name == "List");
    assert(parsed->declaration.methods[0].parameters[1].type.arguments[0].name == "UInt16");
    assert(parsed->declaration.methods[0].results.size() == 2);
    assert(parsed->declaration.methods[1].parameters.empty());
    assert(parsed->declaration.methods[1].results.empty());

    auto duplicate = parse(R"(@0x1; interface I { a @2 () -> (); b @2 () -> (); })");
    assert(!duplicate);
    assert(duplicate.error().message.find("duplicate method ordinal") != std::string::npos);
    assert(duplicate.error().location.line == 1);

    auto generic = parse(R"(@0x1; interface I { a @0 (x :Map<Text, UInt8>) -> (); })");
    assert(!generic);
    assert(generic.error().message.find("generic") != std::string::npos);

    auto annotation = parse(R"(@0x1; interface I { a @0 () -> () $doc("x"); })");
    assert(!annotation);
    assert(annotation.error().message.find("annotation") != std::string::npos);

    auto whole_file = parse(R"(@0x1; struct S {})");
    assert(!whole_file);
    assert(whole_file.error().message.find("standalone interface") != std::string::npos);

    auto limited = parse(R"(@0x1; interface I {})", {.max_bytes = 4});
    assert(!limited);
    assert(limited.error().message.find("byte limit") != std::string::npos);
}
