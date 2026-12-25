// SPDX-License-Identifier: Apache-2.0
#include "../support/cx/model/capnp_schema.hpp"
#include "../support/cx/model/capnp_schema_emit.hpp"

#include <iostream>
#include <string_view>

namespace {
namespace schema = cx::model::capnp::schema;

bool check(bool condition, std::string_view message) {
    if (!condition) std::cerr << message << '\n';
    return condition;
}

bool check_metadata(const schema::Document& doc) {
    if (!check(doc.file_id == 0xdadbeef012345678ULL, "file ID")) return false;
    if (!check(doc.declarations.size() == 2, "declaration count")) return false;
    const auto& record = doc.declarations[0];
    if (!check(record.kind == schema::Kind::structure && record.name == "Value", "struct")) return false;
    if (!check(record.fields.size() == 4, "field count")) return false;
    const auto& fields = record.fields;
    if (!check(fields[0].name == "label" && fields[0].ordinal == 0 && !fields[0].union_member, "ordinary field")) return false;
    if (!check(fields[1].name == "empty" && fields[1].ordinal == 1 && fields[1].union_member && fields[1].type.name == "Void", "first union arm")) return false;
    if (!check(fields[2].name == "number" && fields[2].ordinal == 2 && fields[2].union_member && fields[2].type.name == "Int64", "second union arm")) return false;
    if (!check(fields[3].name == "active" && fields[3].ordinal == 3 && !fields[3].union_member, "field after union")) return false;
    const auto& iface = doc.declarations[1];
    if (!check(iface.kind == schema::Kind::interface_type && iface.name == "Service", "interface")) return false;
    if (!check(iface.id && *iface.id == 0xcafebabecafebabeULL, "interface ID")) return false;
    if (!check(iface.interface_extends.size() == 2 && iface.interface_extends[0] == "Reader" && iface.interface_extends[1] == "Writer", "extends")) return false;
    if (!check(iface.interface_methods.size() == 2, "method count")) return false;
    const auto& read = iface.interface_methods[0];
    if (!check(read.name == "read" && read.ordinal == 0, "read method")) return false;
    if (!check(read.parameters.size() == 1 && read.parameters[0].name == "key" && read.parameters[0].type.name == "Text", "read parameters")) return false;
    if (!check(read.results.size() == 2 && read.results[0].name == "value" && read.results[0].type.name == "Value" && read.results[1].name == "found" && read.results[1].type.name == "Bool", "read results")) return false;
    const auto& ping = iface.interface_methods[1];
    return check(ping.name == "ping" && ping.ordinal == 1 && ping.parameters.empty() && ping.results.empty(), "empty method signature");
}

bool generic_interface_round_trip() {
    constexpr std::string_view source = R"capnp(@0xdadbeef012345678;
struct Holder(T) { value @0 :T; }
interface Generic(T, U) {
  exchange @0 (items :List(T), value :U) -> (result :T);
}
)capnp";
    auto parsed = schema::parse(source);
    if (!check(parsed.has_value(), "parse generic interface")) return false;
    auto emitted = schema::emit(*parsed);
    if (!check(emitted.has_value(), "emit generic interface")) return false;
    auto round = schema::parse(*emitted);
    if (!check(round.has_value() && round->declarations.size() == 2, "reparse generic interface")) return false;
    const auto& generic = round->declarations[1];
    if (!check(generic.kind == schema::Kind::interface_type &&
               generic.generic_parameters == std::vector<std::string>{"T", "U"},
               "generic interface parameters retained in order")) return false;
    if (!check(round->declarations[0].generic_parameters == std::vector<std::string>{"T"},
               "generic struct control")) return false;
    const auto& method = generic.interface_methods.front();
    if (!check(method.ordinal == 0 && method.parameters.size() == 2 &&
               method.parameters[0].type.name == "List" &&
               method.parameters[0].type.arguments[0].name == "T" &&
               method.parameters[1].type.name == "U" &&
               method.results[0].type.name == "T", "generic method signature retained")) return false;
    auto duplicate = schema::parse("@0xdadbeef012345678; interface Bad(T,T) {}");
    if (!check(!duplicate, "duplicate generic parameter rejected")) return false;
    std::cout << "PASS Capnp generic interface source parameter roundtrip\n";
    return true;
}

bool interface_annotation_round_trip() {
    constexpr std::string_view source = R"capnp(@0xdadbeef012345678;
annotation flags @0xcafebabecafebabe (struct, interface) :Text;
interface Service $flags("service") {
  ping @0 () -> ();
}
struct Record $flags("record") { value @0 :UInt16; }
)capnp";
    const auto parsed = schema::parse(source);
    if (!parsed) std::cerr << parsed.error().message << " at " << parsed.error().location.line << ":" << parsed.error().location.column << "\n";
    if (!check(parsed.has_value(), "parse interface annotation target")) return false;
    if (!check(parsed->annotation_declarations.size() == 1 &&
               parsed->annotation_declarations[0].location.line == 2 &&
               parsed->annotation_declarations[0].location.column == 1,
               "annotation declaration starts at keyword")) return false;
    const auto emitted = schema::emit(*parsed);
    if (!check(emitted.has_value() &&
               emitted->find("(struct, interface)") != std::string::npos,
               "emit ordered interface annotation targets")) return false;
    const auto round = schema::parse(*emitted);
    if (!check(round.has_value(), "reparse interface annotation target")) return false;
    const auto& a = round->annotation_declarations.front();
    if (!check(a.name == "flags" && a.id == 0xcafebabecafebabeULL &&
               a.targets == std::vector<schema::AnnotationTarget>{
                   schema::AnnotationTarget::structure, schema::AnnotationTarget::interface_type} &&
               a.value_type.name == "Text", "retained annotation metadata")) return false;
    for (std::size_t i = 0; i < 2; ++i) {
        const auto& before = parsed->declarations[i].annotations;
        const auto& after = round->declarations[i].annotations;
        if (!check(after.size() == 1 && after[0].name == before[0].name &&
                   after[0].expression == before[0].expression,
                   "retained annotation application")) return false;
    }
    auto duplicate = schema::parse("@0xdadbeef012345678; annotation x @0xcafebabecafebabe (interface, interface) :Void;");
    if (!check(!duplicate, "duplicate interface annotation target rejected")) return false;
    std::cout << "PASS Capnp interface annotation declaration target roundtrip\n";
    return true;
}

bool local_annotation_targets() {
    auto valid = schema::parse(R"capnp(@0xdadbeef012345678;
$external.tag;
struct Box {
  value @0 :UInt16 $fieldNote;
  enum Mode { enabled @0 $memberNote; }
}
annotation fieldNote @0xcafebabecafebabe (field) :Void;
annotation memberNote @0xcafebabecafebabf (enumerant) :Void;
)capnp");
    if (!check(valid.has_value() && valid->annotations[0].name == "external.tag" &&
               valid->declarations[0].fields[0].annotations[0].name == "fieldNote" &&
               valid->declarations[0].nested[0].enumerators[0].annotations[0].name == "memberNote",
               "forward local targets and unresolved references retained")) return false;
    const std::string_view invalid[] = {
        "@1; annotation only @2 (field) :Void; $only;",
        "@1; annotation only @2 (field) :Void; struct Box $only {}",
        "@1; annotation only @2 (struct) :Void; struct Box { x @0 :UInt16 $only; }",
        "@1; annotation only @2 (struct) :Void; enum Mode $only { on @0; }",
        "@1; annotation only @2 (enum) :Void; enum Mode { on @0 $only; }",
        "@1; interface Service $only {} annotation only @2 (field) :Void;"
    };
    for (auto input : invalid) {
        auto result = schema::parse(input);
        if (!check(!result && result.error().message == "annotation target not declared: only" &&
                   result.error().location.offset == input.find("$only"),
                   "incorrect target rejected at application")) return false;
    }
    auto duplicate = schema::parse("@1; annotation x @2 (field) :Void; annotation x @3 (struct) :Void;");
    if (!check(!duplicate && duplicate.error().message == "duplicate annotation declaration: x",
               "ambiguous local declaration rejected")) return false;
    std::cout << "PASS Capnp local annotation target validity including forward and nested use\n";
    return true;
}

} // namespace

int main() {
    constexpr std::string_view source = R"capnp(
@0xdadbeef012345678;
struct Value {
  label @0 :Text;
  union {
    empty @1 :Void;
    number @2 :Int64;
  }
  active @3 :Bool;
}
interface Service @0xcafebabecafebabe extends(Reader, Writer) {
  read @0 (key :Text) -> (value :Value, found :Bool);
  ping @1 () -> ();
}
)capnp";
    auto parsed = schema::parse(source);
    if (!parsed) {
        std::cerr << "Parse failed: " << parsed.error().message << '\n';
        return 1;
    }
    if (!check_metadata(*parsed)) return 1;
    auto emitted = schema::emit(*parsed);
    if (!emitted) {
        std::cerr << "Emit failed: " << emitted.error().message << '\n';
        return 1;
    }
    auto round_trip = schema::parse(*emitted);
    if (!round_trip) {
        std::cerr << "Emitted schema failed to parse: " << round_trip.error().message << '\n';
        return 1;
    }
    if (!check_metadata(*round_trip)) return 1;
    if (!generic_interface_round_trip()) return 1;
    if (!interface_annotation_round_trip()) return 1;
    if (!local_annotation_targets()) return 1;
    return 0;
}
