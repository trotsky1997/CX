// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_schema_constants.hpp>
#include <cstdlib>
#include <iostream>
#include <string_view>
using namespace cx::model::capnp::schema;
void require(bool condition, const char* message) {
    if (!condition) { std::cerr << message << '\n'; std::exit(1); }
}
int main() {
    constexpr std::string_view source = R"capnp(@0xabcdef0123456789;
# const commented :UInt16 = 1;
// const ignored :UInt16 = 2;
/*
  const ignoredAgain :UInt16 = 3;
*/
struct Keep { field @0 :UInt16; }
const actual :UInt16 = 7;
)capnp";
    auto parsed = parse_constants(source);
    require(parsed.has_value(), "comment-aware extraction");
    require(parsed->constants.size() == 1 && parsed->constants[0].name == "actual", "only actual constant");
    require(parsed->constants[0].location.line == 8, "original line through block comment");
    require(source.substr(parsed->constants[0].location.offset, 6) == "actual", "original name offset");
    require(parsed->schema.declarations.size() == 1, "existing schema retained");
    auto layout = layout_document(parsed->schema);
    require(layout.has_value(), "comment fixture layout");
    auto result = resolve_constant(parsed->constants[0], *layout);
    require(result && result->bits == 7, "real scalar constant resolution");
    constexpr std::string_view unfinished = "@0xabcdef0123456789;\n/* comment";
    auto invalid = parse_constants(unfinished);
    require(!invalid && invalid.error().code == ConstantErrorCode::syntax, "unterminated comment");
    require(invalid.error().location.line == 2 && invalid.error().location.column == 1, "comment source location");
    std::cout << "PASS Capnp constant extraction comment syntax and source locations\n";
}
