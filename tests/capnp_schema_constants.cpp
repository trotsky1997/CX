// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_schema_constants.hpp>
#include <cx/model/capnp_schema_emit.hpp>
#include <cx/model/capnp_link_imports.hpp>

#include <bit>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <string_view>

namespace {
using namespace cx::model::capnp::schema;

void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}

void extraction() {
    constexpr std::string_view source=R"capnp(@0xbabecafebabecafe;
using Other = import "other.capnp";
struct Record {
  value @0 :UInt32;
}
enum Color {
  red @0;
  blue @1;
}
const records :List(Record) = [(value = 1), (value = 2)];
const greeting :Text = "quoted \";[()]\" and \\ slash";
const count :UInt16 = 42;
)capnp";
    auto doc=parse_constants(source);
    require(doc.has_value(), "parse constants");
    require(doc->schema.file_id == 0xbabecafebabecafeULL, "file ID retained");
    require(doc->schema.imports.size() == 1 && doc->schema.imports[0].path == "other.capnp", "import retained");
    require(doc->schema.declarations.size() == 2, "declarations retained");
    require(doc->schema.declarations[0].fields[0].name == "value", "struct field retained");
    require(doc->constants.size() == 3, "constant count");
    const auto& c=doc->constants[0];
    require(c.name == "records" && c.type.name == "List", "constant type");
    require(c.type.arguments.size() == 1 && c.type.arguments[0].name == "Record", "list argument");
    require(c.source_value == "[(value = 1), (value = 2)]", "balanced source value");
    require(source.substr(c.location.offset, c.name.size()) == c.name && c.location.line == 10, "original location");
    require(doc->constants[1].source_value == R"("quoted \";[()]\" and \\ slash")", "escaped string");
    require(doc->constants[2].source_value == "42", "scalar source");
    auto unlinked=layout_document(doc->schema);
    require(!unlinked && unlinked.error().message ==
        "Imported schemas require an explicitly resolved document set",
        "unlinked import must be rejected");
    require(unlinked.error().location.offset == doc->schema.imports[0].location.offset,
        "unlinked import error has original location");
    // The extraction fixture contains an explicit import. Preserve it and
    // exercise the supported in-memory resolution path before layout.
    auto schema_source=emit(doc->schema);
    require(schema_source.has_value(), "emit retained schema");
    int loaded=0;
    auto loader=[&](std::string_view key, std::string_view containing)
        -> std::expected<ImportSource,Error> {
        if (key != "other.capnp" || containing != "root.capnp")
            return std::unexpected(Error{{}, "Unexpected fixture import"});
        ++loaded;
        return ImportSource{"other.capnp", "@0xabcdef0123456789; struct Imported { value @0 :UInt16; }"};
    };
    auto graph=parse_import_graph("root.capnp", *schema_source, loader);
    require(graph.has_value() && loaded == 1, "resolve explicit in-memory import");
    auto linked=link_import_graph(*graph);
    require(linked.has_value() && linked->document.imports.empty(), "link retained schema");
    require(linked->document.file_id == doc->schema.file_id, "root file identity retained");
    require(linked->provenance.size() == 3, "declaration provenance retained");
    auto layout=layout_document(linked->document);
    require(layout.has_value(), "layout explicitly linked retained schema");
    require(layout->structures.size() == 2 && layout->enumerations.size() == 1, "root/import layout");
    auto count=resolve_constant(doc->constants[2], *layout);
    require(count && count->kind == WireType::uint16 && count->bits == 42, "resolve unsigned");
    auto unsupported=resolve_constant(c, *layout);
    require(!unsupported && unsupported.error().code == ConstantErrorCode::unsupported_type, "reject list resolution");
}

void errors() {
    auto duplicate=parse_constants("@0xabcdef0123456789; const x :Bool = true; const x :Bool = false;");
    require(!duplicate && duplicate.error().code == ConstantErrorCode::duplicate_name, "duplicate constants");
    auto collision=parse_constants("@0xabcdef0123456789; struct Foo {} const Foo :Bool = true;");
    require(!collision && collision.error().code == ConstantErrorCode::duplicate_name, "declaration collision");
    auto mismatch=parse_constants("@0xabcdef0123456789; const x :List(UInt8) = [1, 2);");
    require(!mismatch && mismatch.error().code == ConstantErrorCode::syntax, "mismatched delimiters");
    auto unterminated=parse_constants("@0xabcdef0123456789; const x :Text = \"abc");
    require(!unterminated && unterminated.error().code == ConstantErrorCode::syntax, "unterminated string");
    ConstantOptions limits;
    limits.max_constants=1;
    auto many=parse_constants("@0xabcdef0123456789; const x :Bool = true; const y :Bool = false;", limits);
    require(!many && many.error().code == ConstantErrorCode::limit, "constant limit");
    limits.max_constants=10;
    limits.max_value_depth=1;
    auto deep=parse_constants("@0xabcdef0123456789; const x :List(List(UInt8)) = [[1]];", limits);
    require(!deep && deep.error().code == ConstantErrorCode::limit, "value depth limit");
    limits.parse_limits.max_bytes=4;
    auto bytes=parse_constants("@0xabcdef0123456789;", limits);
    require(!bytes && bytes.error().code == ConstantErrorCode::limit, "byte limit");
}

void resolution() {
    auto doc=parse_constants(R"capnp(@0xabcdef0123456789;
enum Color { red @0; blue @1; }
const color :Color = blue;
const negative :Int8 = -128;
const large :UInt64 = 0xffffffffffffffff;
const flag :Bool = true;
const fraction :Float32 = 1.5;
const nothing :Void = void;
)capnp");
    require(doc.has_value(), "parse scalar constants");
    auto layout=layout_document(doc->schema);
    require(layout.has_value(), "enum layout");
    auto color=resolve_constant(doc->constants[0], *layout);
    require(color && color->kind == WireType::enumeration && color->bits == 1 && color->enum_name == "blue", "enum ordinal");
    auto negative=resolve_constant(doc->constants[1], *layout);
    require(negative && negative->bits == 128, "signed wire bits");
    auto large=resolve_constant(doc->constants[2], *layout);
    require(large && large->bits == std::numeric_limits<std::uint64_t>::max(), "uint64 maximum");
    auto flag=resolve_constant(doc->constants[3], *layout);
    require(flag && flag->bits == 1, "boolean");
    auto fraction=resolve_constant(doc->constants[4], *layout);
    require(fraction && fraction->bits == std::bit_cast<std::uint32_t>(1.5f), "float bits");
    require(resolve_constant(doc->constants[5], *layout).has_value(), "void");
    auto bad=doc->constants[1];
    bad.source_value="128";
    auto overflow=resolve_constant(bad, *layout);
    require(!overflow && overflow.error().code == ConstantErrorCode::invalid_value, "signed overflow");
    bad=doc->constants[2];
    bad.source_value="-1";
    require(!resolve_constant(bad, *layout), "negative unsigned");
    bad=doc->constants[0];
    bad.source_value="green";
    require(!resolve_constant(bad, *layout), "unknown enumerant");
    bad.source_value="Color.blue";
    require(resolve_constant(bad, *layout).has_value(), "qualified enumerant");
    bad.type.name="Missing";
    auto unknown=resolve_constant(bad, *layout);
    require(!unknown && unknown.error().code == ConstantErrorCode::unknown_type, "unknown type");
}
} // namespace

int main() {
    extraction();
    errors();
    resolution();
    std::cout << "PASS Capnp constants suite with explicit in-memory import contract\n";
}
