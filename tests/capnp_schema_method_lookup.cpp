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
void declared_method_lookup_fixture() {
    std::optional<schema::MethodDescription> owned;
    constexpr std::string_view source=R"capnp(@1;
struct Outer {
  interface Reader @0xaabbccddeeff0011 extends(Missing.Base) {
    read @0 (key :Text) -> (values :List(UInt16));
  }
}
)capnp";
    {
        auto doc=schema::parse(source);
        assert(doc);
        schema::DeclarationIdentity path=std::vector<std::string>{"Outer","Reader"};
        auto by_name=schema::lookup_declared_method(*doc,path,std::string("read"));
        auto by_id=schema::lookup_declared_method(*doc,0xaabbccddeeff0011ULL,std::uint16_t{0});
        assert(by_name && by_id);
        assert(by_name->declaring_interface=="Outer.Reader" && by_id->method.name=="read");
        assert(by_name->method.location.offset==source.find("read @"));
        auto missing=schema::lookup_declared_method(*doc,path,std::string("base_method"));
        assert(!missing && missing.error()==schema::MethodLookupError::unknown_method);
        auto wrong_kind=schema::lookup_declared_method(*doc,std::vector<std::string>{"Outer"},std::uint16_t{0});
        assert(!wrong_kind && wrong_kind.error()==schema::MethodLookupError::not_interface);
        auto unknown=schema::lookup_declared_method(*doc,std::vector<std::string>{"Absent"},std::uint16_t{0});
        assert(!unknown && unknown.error()==schema::MethodLookupError::unknown_declaration);
        auto inherited_lookup=schema::lookup_method(*doc,path,std::string("read"),{});
        assert(!inherited_lookup && inherited_lookup.error()==schema::MethodLookupError::missing_interface_index);
        owned=std::move(*by_name);
    }
    assert(owned && owned->interface_id==0xaabbccddeeff0011ULL);
    assert(owned->method.parameters[0].type.name=="Text");
    assert(owned->method.results[0].type.name=="List" && owned->method.results[0].type.arguments[0].name=="UInt16");
    std::cout << "PASS Capnp directly declared source method lookup without inheritance index\n";
}
void interface_index_kind_fixture() {
    auto schema_doc=schema::parse(R"capnp(@1;
struct Parent { struct Reader {} }
struct Service {}
)capnp");
    auto interface_doc=schema::parse(R"capnp(@1;
struct Parent { interface Reader { read @0 () -> (); } }
interface Service { ping @0 () -> (); }
)capnp");
    assert(schema_doc && interface_doc);
    auto root_index=schema::build_interface_index(*interface_doc,"Service");
    auto child_index=schema::build_interface_index(*interface_doc,"Parent.Reader");
    assert(root_index && child_index);
    const std::vector<index::Index> indices{*root_index,*child_index};
    auto service=schema::query_declaration(*schema_doc,std::vector<std::string>{"Service"},indices);
    auto parent=schema::query_declaration(*schema_doc,std::vector<std::string>{"Parent"},indices);
    assert(service && service->kind==schema::Kind::structure && service->interface_methods.empty());
    assert(parent && parent->children.size()==1 && parent->children.front().interface_methods.empty());
    auto wrong=schema::lookup_method(*schema_doc,std::vector<std::string>{"Service"},std::string("ping"),indices);
    assert(!wrong && wrong.error()==schema::MethodLookupError::not_interface);
    auto wrong_child=schema::lookup_method(*schema_doc,std::vector<std::string>{"Parent","Reader"},std::uint16_t{0},indices);
    assert(!wrong_child && wrong_child.error()==schema::MethodLookupError::not_interface);
    auto positive=schema::query_declaration(*interface_doc,std::vector<std::string>{"Parent"},indices);
    assert(positive && positive->children.front().interface_methods.size()==1);
    auto actual_method=schema::lookup_method(*interface_doc,std::vector<std::string>{"Service"},std::string("ping"),indices);
    assert(actual_method && actual_method->method.name=="ping");
    std::cout << "PASS Capnp interface indices do not attach methods to non-interface declarations\n";
}
void method_owner_metadata_fixture() {
    std::optional<schema::MethodDescription> inherited, direct;
    constexpr std::string_view source=R"capnp(@1;
interface Base $tag("base") { read @0 () -> (value :UInt16); }
interface Derived(T) extends(Base) $tag("derived") {
    ping @1 (value :T) -> ();
}
)capnp";
    {
        auto doc=schema::parse(source);
        assert(doc);
        auto built=schema::build_interface_index(*doc,"Derived");
        assert(built);
        const std::vector<index::Index> indices{*built};
        auto resolved=schema::lookup_method(*doc,std::vector<std::string>{"Derived"},"Base",std::uint16_t{0},indices);
        auto local=schema::lookup_declared_method(*doc,std::vector<std::string>{"Derived"},std::uint16_t{1});
        assert(resolved && local);
        assert(resolved->interface_location.offset==source.find("interface Derived") &&
               local->interface_location.offset==resolved->interface_location.offset);
        inherited=std::move(*resolved);
        direct=std::move(*local);
        auto base=schema::lookup_declared_method(*doc,std::vector<std::string>{"Base"},std::uint16_t{0});
        assert(base && base->generic_parameters.empty() && base->interface_extends.empty());
    }
    assert(inherited && direct && inherited->declaring_interface=="Base" && direct->declaring_interface=="Derived");
    for(const auto* description : {&*inherited,&*direct}) {
        assert(description->interface_annotations.size()==1 &&
               description->interface_annotations[0].expression=="\"derived\"" &&
               description->interface_annotations[0].location.offset==source.find("$tag(\"derived"));
        assert(description->generic_parameters==std::vector<std::string>{"T"});
        assert(description->interface_extends==std::vector<std::string>{"Base"});
    }
    assert(inherited->method.results[0].type.name=="UInt16" && direct->method.parameters[0].type.name=="T");
    std::cout << "PASS Capnp method lookup owns requested interface source context\n";
}
} // namespace

int main() {
    method_lookup_fixture();
    declared_method_lookup_fixture();
    interface_index_kind_fixture();
    method_owner_metadata_fixture();
}
