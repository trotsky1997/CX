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
    return 0;
}
