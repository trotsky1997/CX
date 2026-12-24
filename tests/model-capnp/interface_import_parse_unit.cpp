#include "support/cx/model/capnp_interface.hpp"

#include <cassert>
#include <string_view>

using cx::model::capnp::interface_model::parse;

int main() {
    constexpr std::string_view source = R"CAPNP(@0xded1c0ffee123456;
using common = import "./common.capnp";
using local = import "types/local.capnp";
interface Service extends (common.Base, local.Parent) {
  fetch @0 (key :Text, flags :List(common.Flags.Nested)) -> (value :Data, found :Bool);
  reset @1 () -> ();
})CAPNP";
    auto parsed = parse(source);
    assert(parsed);
    assert(parsed->file_id == 0xded1c0ffee123456ULL);
    assert(parsed->imports.size() == 2);
    assert(parsed->imports[0].alias == "common");
    assert(parsed->imports[0].path == "./common.capnp");
    assert(parsed->imports[0].location.line == 2);
    assert(parsed->imports[1].alias == "local");
    assert(parsed->imports[1].path == "types/local.capnp");
    assert(parsed->declaration.name == "Service");
    assert(parsed->declaration.extends[0] == "common.Base");
    assert(parsed->declaration.extends[1] == "local.Parent");
    assert(parsed->declaration.methods[0].parameters[1].type.arguments[0].name == "common.Flags.Nested");

    constexpr std::string_view duplicate = R"(@0x1;
using shared = import "one.capnp";
using shared = import "two.capnp";
interface I {})";
    auto duplicate_result = parse(duplicate);
    assert(!duplicate_result);
    assert(duplicate_result.error().message.find("duplicate import alias") != std::string::npos);
    assert(duplicate_result.error().location.line == 3);
    assert(duplicate_result.error().location.column == 7);

    constexpr std::string_view malformed = R"(@0x1;
using bad = import "../outside.capnp";
interface I {})";
    auto parent_path = parse(malformed);
    assert(parent_path && parent_path->imports.front().path=="../outside.capnp");
    const auto bad_path=parse("@0x1; using empty = import \"\"; interface I {}");
    assert(!bad_path);

    constexpr std::string_view malformed_type = R"(@0x1;
using common = import "common.capnp";
interface I { call @0 (value :common.) -> (); })";
    auto bad_type = parse(malformed_type);
    assert(!bad_type);
    assert(bad_type.error().message.find("expected name after namespace separator") != std::string::npos);
    assert(bad_type.error().location.line == 3);
    assert(bad_type.error().location.column == 39);
}
