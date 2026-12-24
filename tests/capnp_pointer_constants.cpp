// SPDX-License-Identifier: Apache-2.0
#include "cx/model/capnp_pointer_constants.hpp"

#include <cassert>
#include <cstdint>
#include <string>
#include <utility>

using namespace cx::model::capnp::schema;

namespace {

const char* source=R"capnp(
@0xbac6e12d57b34091;
enum Color { red @0; blue @1; }
struct Item {
  count @0 :Int16 = 7;
  label @1 :Text = "default";
  color @2 :Color;
  union {
    none @3 :Void;
    active @4 :Bool;
  }
}
const greeting :Text = "hello\nworld";
const bytes :Data = 0x"00ff 7e";
const numbers :List(Int16) = [-32768, 0, 32767];
const item :Item = (count = -2, label = "hi", color = blue, active = true);
const items :List(Item) = [(count = 1), ()];
)capnp";

ConstantDeclaration make_constant(Type type, std::string expression) {
    return {"test",std::move(type),std::move(expression),{}, {}};
}
Type named(std::string name) { return {std::move(name),{}}; }
Type list_of(Type element) { return {"List",{std::move(element)}}; }

void test_parsed_constants() {
    auto parsed=parse_constants(source);
    assert(parsed);
    auto layout=layout_document(parsed->schema);
    assert(layout);
    assert(parsed->constants.size()==5);
    auto resolve=[&](std::size_t i) {
        return resolve_pointer_constant(parsed->constants.at(i),*layout);
    };
    auto text=resolve(0);
    assert(text && text->type.kind==WireType::text);
    assert(text->value.text=="hello\nworld");
    auto data=resolve(1);
    assert(data && data->type.kind==WireType::data);
    assert(data->value.text.size()==3);
    assert(static_cast<unsigned char>(data->value.text[0])==0);
    assert(static_cast<unsigned char>(data->value.text[1])==255);
    assert(data->value.text[2]=='~');
    auto numbers=resolve(2);
    assert(numbers && numbers->value.elements.size()==3);
    assert(numbers->value.elements[0].bits==0x8000);
    assert(numbers->value.elements[2].bits==0x7fff);
    auto item=resolve(3);
    assert(item && item->type.declaration=="Item");
    assert(item->value.names.size()==4);
    assert(item->value.names[0]=="count");
    assert(item->value.elements[0].bits==0xfffe);
    assert(item->value.elements[1].text=="hi");
    assert(item->value.elements[2].bits==1);
    assert(item->value.elements[3].bits==1);
    auto items=resolve(4);
    assert(items && items->value.elements.size()==2);
    assert(items->value.elements[1].names.empty());
    assert(items->value.elements[1].elements.empty());
}

void test_errors_and_limits() {
    auto parsed=parse_constants(source);
    assert(parsed);
    auto layout=layout_document(parsed->schema);
    assert(layout);
    auto check=[&](Type type, std::string expression, ConstantErrorCode code) {
        auto r=resolve_pointer_constant(make_constant(std::move(type),std::move(expression)),*layout);
        assert(!r && r.error().code==code);
    };
    check(list_of(named("UInt8")),"[256]",ConstantErrorCode::invalid_value);
    check(list_of(named("UInt8")),"[-1]",ConstantErrorCode::invalid_value);
    check(list_of(named("Int64")),"[9223372036854775808]",ConstantErrorCode::invalid_value);
    check(named("Item"),"(missing = 1)",ConstantErrorCode::invalid_value);
    check(named("Item"),"(count = 1, count = 2)",ConstantErrorCode::invalid_value);
    check(named("Item"),"(none = void, active = true)",ConstantErrorCode::invalid_value);
    check(named("Item"),"(color = green)",ConstantErrorCode::invalid_value);
    check(named("Text"),"otherConstant",ConstantErrorCode::invalid_value);
    check(named("Text"),"\"x\" trailing",ConstantErrorCode::syntax);
    check(named("Data"),"0x\"0g\"",ConstantErrorCode::invalid_value);
    check(named("foreign.Item"),"()",ConstantErrorCode::unknown_type);
    check(named("Int32"),"1",ConstantErrorCode::unsupported_type);
    check(Type{"List",{}},"[]",ConstantErrorCode::schema);
    PointerConstantOptions limits;
    limits.max_values=2;
    auto count=resolve_pointer_constant(make_constant(list_of(named("Bool")),"[true, false]"),*layout,limits);
    assert(!count && count.error().code==ConstantErrorCode::limit);
    limits={};
    limits.max_depth=1;
    auto depth=resolve_pointer_constant(make_constant(list_of(list_of(named("Bool"))),"[[true]]"),*layout,limits);
    assert(!depth && depth.error().code==ConstantErrorCode::limit);
    limits={};
    limits.max_bytes=2;
    auto bytes=resolve_pointer_constant(make_constant(named("Text"),"\"abc\""),*layout,limits);
    assert(!bytes && bytes.error().code==ConstantErrorCode::limit);
    auto located=make_constant(named("Text"),"\n  \"x\" junk");
    located.value_location={100,5,4};
    auto error=resolve_pointer_constant(located,*layout);
    assert(!error && error.error().location.line==6);
    assert(error.error().location.column==7);
    assert(error.error().location.offset==107);
}

void test_scalar_wire_bits() {
    auto parsed=parse_constants(source);
    assert(parsed);
    auto layout=layout_document(parsed->schema);
    assert(layout);
    auto integers=resolve_pointer_constant(make_constant(list_of(named("UInt64")),
        "[0xffffffffffffffff]"),*layout);
    assert(integers && integers->value.elements[0].bits==UINT64_MAX);
    auto floats=resolve_pointer_constant(make_constant(list_of(named("Float32")),"[1.0, -0.0]"),*layout);
    assert(floats && floats->value.elements[0].bits==0x3f800000);
    assert(floats->value.elements[1].bits==0x80000000);
    auto escaped=resolve_pointer_constant(make_constant(named("Text"),"\"\\u00e9\\x21\""),*layout);
    assert(escaped && escaped->value.text=="\xc3\xa9!");
}

} // namespace

int main() {
    test_parsed_constants();
    test_errors_and_limits();
    test_scalar_wire_bits();
}
