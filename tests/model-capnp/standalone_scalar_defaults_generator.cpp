// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_schema_codegen.hpp>
#include <cassert>
#include <fstream>
#include <iostream>
using namespace cx::model::capnp::schema;
int main(int argc,char**argv) {
    assert(argc == 2);
    auto document = parse(R"capnp(@0xded1c0decafef00d;
enum Shade { red @0; blue @1; }
struct Sample {
  name @0 :Text;
  count @1 :UInt32 = 7;
  values @2 :List(UInt16);
  shade @3 :Shade = blue;
  signedValue @4 :Int16 = -12;
  flag @5 :Bool = true;
  fraction @6 :Float32 = 1.5;
}
)capnp");
    assert(document);
    auto header = generate_cpp(*document, "example");
    assert(header && header->find("std::uint32_t count = std::uint32_t{7ULL};") != std::string::npos);
    std::ofstream out(argv[1]); out << *header; assert(out);
    std::size_t failures = 0;
    for (auto source : {
        "@0xded1c0decafef00d; struct Sample { value @0 :UInt8 = 256; }",
        "@0xded1c0decafef00d; struct Sample { value @0 :UInt32 = 1 + 2; }",
        "@0xded1c0decafef00d; struct Sample { value @0 :Text = \"hello\"; }"}) {
        auto input = parse(source); assert(input);
        auto failure = generate_cpp(*input,"example"); assert(!failure);
        assert(!failure.error().message.empty() && failure.error().location.line == 1);
        ++failures;
    }
    std::cout << "generated_header_bytes=" << header->size() << " scalar_defaults=5 source_diagnostics=" << failures << '\n';
}
