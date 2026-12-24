// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_schema_method_lookup.hpp>

#include <cassert>
#include <iostream>
#include <cstdint>
#include <string>
#include <vector>

namespace {
namespace schema = cx::model::capnp::schema;
namespace index = cx::model::capnp::interface_index;
namespace model = cx::model::capnp::interface_model;

void method_lookup_fixture() {
    auto parsed = schema::parse(R"capnp(
@0xdeadbeefdeadbeef;
interface Base @0x8123456789abcdef {
  fetch @0 (key :Text) -> (value :Text);
}
interface Derived @0x9123456789abcdef extends(Base) {
  fetch @0 (count :UInt32) -> (ok :Bool);
  reset @1 () -> ();
}
)capnp");
    if(!parsed)std::cerr<<parsed.error().message<<'\n';
    assert(parsed);

    auto built = schema::build_interface_index(*parsed, "Derived");
    assert(built);
    std::vector<index::Index> indices;
    indices.push_back(*built);
    schema::DeclarationIdentity path = std::vector<std::string>{"Derived"};
    schema::DeclarationIdentity id = std::uint64_t{0x9123456789abcdefULL};

    auto ambiguous = schema::lookup_method(*parsed, path, std::string("fetch"), indices);
    assert(!ambiguous && ambiguous.error() == schema::MethodLookupError::ambiguous_method);
    ambiguous = schema::lookup_method(*parsed, id, std::uint16_t{0}, indices);
    assert(!ambiguous && ambiguous.error() == schema::MethodLookupError::ambiguous_method);

    auto inherited = schema::lookup_method(*parsed, id, "Base", std::uint16_t{0}, indices);
    assert(inherited);
    assert(inherited->interface_path == std::vector<std::string>{"Derived"});
    assert(inherited->interface_id == std::uint64_t{0x9123456789abcdefULL});
    assert(inherited->declaring_interface == "Base");
    assert(inherited->method.parameters.at(0).type.name == "Text");
    assert(inherited->method.results.at(0).name == "value");
    auto local = schema::lookup_method(*parsed, path, "Derived", std::string("fetch"), indices);
    assert(local && local->method.parameters.at(0).name == "count");
    auto unique = schema::lookup_method(*parsed, path, std::uint16_t{1}, indices);
    assert(unique && unique->method.name == "reset");
    auto missing = schema::lookup_method(*parsed, path, "Base", std::string("reset"), indices);
    assert(!missing && missing.error() == schema::MethodLookupError::unknown_method);
    auto absent = schema::lookup_method(*parsed, path, std::uint16_t{1}, {});
    assert(!absent && absent.error() == schema::MethodLookupError::missing_interface_index);
    auto unknown = schema::lookup_method(*parsed,
        std::vector<std::string>{"Absent"}, std::uint16_t{0}, indices);
    assert(!unknown && unknown.error() == schema::MethodLookupError::unknown_declaration);
    indices.push_back(*built);
    auto duplicate = schema::lookup_method(*parsed, path, std::uint16_t{1}, indices);
    assert(!duplicate && duplicate.error() == schema::MethodLookupError::ambiguous_interface_index);
    indices.clear();
    assert(inherited->method.results.at(0).type.name == "Text");
}
} // namespace

int main() {
    method_lookup_fixture();
}
