// SPDX-License-Identifier: Apache-2.0
#include "unit.hpp"
#include <cx/model/capnp_bound_codegen.hpp>
#include <string_view>
namespace schema=cx::model::capnp::schema;
std::string generated(std::string_view source){auto parsed=schema::parse(source);CHECK(parsed);auto code=schema::generate_bound_cpp(*parsed,"project::models");CHECK(code);return std::move(*code);}
int main(){
    const auto code=generated(R"(@0xb102030405060708;
      struct Mixed {
        flag @0 :Bool = true;
        large @1 :UInt64 = 0xffffffffffffffff;
        small @2 :UInt8 = 7;
        half @3 :UInt16 = 9;
        word @4 :UInt32 = 11;
        name @5 :Text = "Ada";
      }
    )");
    CHECK(code.find("namespace project {")!=std::string::npos);CHECK(code.find("namespace models {")!=std::string::npos);
    CHECK(code.find("cp::wire_schema({2, 1}")!=std::string::npos);
    CHECK(code.find("cp::scalar_field(0, 0,")!=std::string::npos);
    CHECK(code.find("cp::scalar_field(1, 64,")!=std::string::npos);
    CHECK(code.find("cp::scalar_field(2, 8,")!=std::string::npos);
    CHECK(code.find("cp::scalar_field(3, 16,")!=std::string::npos);
    CHECK(code.find("cp::scalar_field(4, 32,")!=std::string::npos);
    CHECK(code.find("cp::pointer_field(5, 0,")!=std::string::npos);
    CHECK(code.find("std::uint64_t{0xffffffffffffffffULL}")!=std::string::npos);
    CHECK(code.find("std::string(\"Ada\", 3)")!=std::string::npos);
    CHECK(code.find("static auto cx_fields()")!=std::string::npos);
    const auto types=generated(R"(@0xb102030405060708;
      enum State { off @0; on @1; }
      struct Parent {
        child @0 :Child = (name = "Ada", age = 9);
        states @1 :List(State) = [off, on];
        binary @2 :Data = 0x"00 ff";
        matrix @3 :List(List(UInt16)) = [[1, 2], []];
        nothing @4 :Void = void;
        children @5 :List(Child);
      }
      struct Child { name @0 :Text; age @1 :UInt8; }
    )");
    CHECK(types.find("struct Child {")<types.find("struct Parent {"));
    CHECK(types.find("enum class State : std::uint16_t")!=std::string::npos);
    CHECK(types.find("std::vector<State> states")!=std::string::npos);
    CHECK(types.find("value.push_back(State::off)")!=std::string::npos);
    CHECK(types.find("::cx::Buffer::copy(std::array<std::byte, 2>{std::byte{0x0u}, std::byte{0xffu}})")!=std::string::npos);
    CHECK(types.find("std::vector<std::vector<std::uint16_t>> matrix")!=std::string::npos);
    CHECK(types.find("value.name = std::string(\"Ada\", 3)")!=std::string::npos);
    CHECK(types.find("cp::void_field(4,")!=std::string::npos);
    const auto nested=generated(R"(@0xb102030405060708;
      struct Outer { item @0 :Inner = (kind = Kind.second); struct Inner { kind @0 :Kind; enum Kind { first @0; second @1; } } }
    )");
    CHECK(nested.find("enum class Outer_Inner_Kind")!=std::string::npos);
    CHECK(nested.find("Outer_Inner_Kind::second")!=std::string::npos);
    CHECK(nested.find("struct Outer_Inner {")<nested.find("struct Outer {"));
    const auto union_code=generated(R"(@0xb102030405060708;
      struct Choice { header @0 :Bool; union { none @1 :Void; count @2 :UInt32 = 7; name @3 :Text; } tail @4 :UInt8; }
    )");
    CHECK(union_code.find("enum class Which : std::uint16_t")!=std::string::npos);
    CHECK(union_code.find("Which cx_which = static_cast<Which>(0)")!=std::string::npos);
    CHECK(union_code.find("cp::union_case<&Choice::cx_which>(16, 0, cp::void_field(1,")!=std::string::npos);
    CHECK(union_code.find("cp::union_case<&Choice::cx_which>(16, 1, cp::scalar_field(2, 32,")!=std::string::npos);
    CHECK(union_code.find("cp::union_case<&Choice::cx_which>(16, 2, cp::pointer_field(3, 0,")!=std::string::npos);
    // C++ names are escaped separately from schema names; no user expression is pasted as C++.
    const auto escaped=generated(R"(@0xb102030405060708;
      struct Keyword { class @0 :Text = "\"; # not C++\n"; cx_capnp @1 :UInt8; }
    )");
    CHECK(escaped.find("std::string class_")!=std::string::npos);
    CHECK(escaped.find("cx_capnp_field")!=std::string::npos);
    CHECK(escaped.find("field<&Keyword::class_>(\"class\")")!=std::string::npos);
    const auto floats=generated(R"(@0xb102030405060708; struct Numeric { min @0 :Int8 = -128; zero @1 :Float64 = -0.0; })");
    CHECK(floats.find("std::bit_cast<std::int8_t>(std::uint8_t{0x80u})")!=std::string::npos);
    CHECK(floats.find("std::bit_cast<double>(std::uint64_t{0x8000000000000000ULL})")!=std::string::npos);
    auto recursive=schema::parse(R"(@0xb102030405060708; struct Node { next @0 :Node; })");CHECK(recursive);
    auto recursion=schema::generate_bound_cpp(*recursive,"project");CHECK(!recursion);CHECK(recursion.error().message.find("Recursive")!=std::string::npos);
    auto input=schema::parse(R"(@0xb102030405060708; struct Small { value @0 :UInt32; })");CHECK(input);
    CHECK(!schema::generate_bound_cpp(*input,"project::"));CHECK(!schema::generate_bound_cpp(*input,"class"));
    schema::BoundCodegenOptions limited;limited.max_output_bytes=16;CHECK(!schema::generate_bound_cpp(*input,"project",limited));
    auto first=schema::generate_bound_cpp(*input,"project");auto second=schema::generate_bound_cpp(*input,"project");CHECK(first);CHECK(second);CHECK(*first==*second);

    auto chain=schema::parse(R"(@0xb102030405060708; struct A { child @0 :B; } struct B { child @0 :C; } struct C { value @0 :UInt32; })");CHECK(chain);
    schema::BoundCodegenOptions depth;depth.layout.max_depth=1;CHECK(!schema::generate_bound_cpp(*chain,"project",depth));

    auto dag=schema::parse(R"(@0xb102030405060708; struct A { child @0 :C; } struct B { child @0 :X; } struct X { child @0 :C; } struct C { child @0 :D; } struct D { value @0 :UInt32; })");CHECK(dag);
    depth.layout.max_depth=2;CHECK(!schema::generate_bound_cpp(*dag,"project",depth));
}
