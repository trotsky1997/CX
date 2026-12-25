// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_model_nested_descriptors.hpp>
#include <cx/model/capnp_dynamic_read.hpp>
#include <cassert>
#include <iostream>

using namespace cx::model::capnp::schema;

int main() {
    constexpr std::uint64_t id=0xabcddcba12345678ULL;
    NestedDescriptorEnum mode{"Mode", {{"ready",1},{"idle",0}}};
    NestedDescriptorModel model{"Record", {
        {"status",0,Type{"Mode",{}},"ready"},
        {"history",1,Type{"List",{Type{"Mode",{}}}},{}}
    }};
    auto binding=bind_nested_descriptor_schema("enum.capnp",id,{model},{mode});
    assert(binding && binding->document.declarations.size()==2);
    assert(binding->document.declarations[0].kind==Kind::enumeration);
    const auto& enum_layout=binding->layout.enumerations.front();
    assert(enum_layout.name=="Mode" && enum_layout.enumerators[0].name=="idle" &&
           enum_layout.enumerators[1].ordinal==1 && enum_layout.enumerators[1].name=="ready");
    const auto& fields=binding->layout.structures.front().fields;
    assert(fields[0].type.kind==WireType::enumeration && fields[0].default_value.bits==1 &&
           fields[1].type.arguments.front().kind==WireType::enumeration);
    auto emitted=emit_nested_descriptor_schema("enum.capnp",id,{model},{mode});
    assert(emitted && emitted->find("enum Mode")!=std::string::npos);
    auto parsed=parse(*emitted);
    assert(parsed && layout_document(*parsed));
    auto input=cx::json::parse(R"({"history":["idle","ready"]})");
    assert(input);
    auto bytes=cx::model::capnp::dynamic::encode(*input,binding->layout,"Record");
    assert(bytes);
    auto decoded=cx::model::capnp::dynamic::decode(bytes->bytes(),binding->layout,"Record");
    assert(decoded && decoded->at("status").string()=="ready" &&
           decoded->at("history").at(0).string()=="idle" && decoded->at("history").at(1).string()=="ready");
    auto explicit_input=cx::json::parse(R"({"status":"idle","history":["ready"]})");
    assert(explicit_input);
    auto explicit_bytes=cx::model::capnp::dynamic::encode(*explicit_input,binding->layout,"Record");
    assert(explicit_bytes);
    auto explicit_result=cx::model::capnp::dynamic::decode(explicit_bytes->bytes(),binding->layout,"Record");
    assert(explicit_result && explicit_result->at("status").string()=="idle");
    auto invalid_input=cx::json::parse(R"({"status":"absent"})");
    assert(invalid_input);
    auto bad=cx::model::capnp::dynamic::encode(*invalid_input,binding->layout,"Record");
    assert(!bad && bad.error().code==cx::model::capnp::dynamic::ErrorCode::unknown_enum);
    auto missing=bind_nested_descriptor_schema("enum.capnp",id,{model});
    assert(!missing);
    auto colliding=mode;colliding.name="Record";
    assert(!bind_nested_descriptor_schema("enum.capnp",id,{model},{colliding}));
    auto duplicate=mode;duplicate.enumerators[1].ordinal=1;
    assert(!bind_nested_descriptor_schema("enum.capnp",id,{model},{duplicate}));
    std::cout << "PASS Capnp nested descriptor enum binding native dynamic roundtrip\n";
}
