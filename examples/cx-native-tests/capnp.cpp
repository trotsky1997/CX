// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_schema_tools.hpp>
#include <cx/model/capnp_model.hpp>
#include <cx/test/unit.hpp>
#include <cx/test/runner_main.hpp>
#include <array>
#include <iostream>
#include <string>
namespace cp=cx::model::capnp;
namespace schema=cp::schema;
namespace dynamic=cp::dynamic;
namespace {
struct Message {
    std::uint32_t count=0;std::string name;
    static constexpr auto cx_capnp(){return cp::wire_schema({1,1},
        cp::scalar_field(0,0,cx::model::field<&Message::count>("count")),
        cp::pointer_field(1,0,cx::model::field<&Message::name>("name")));}
};
CX_TEST("capnp", "owning_typed_roundtrip") {
    const Message input{17,"owned-text"};
    auto encoded=cp::encode_model(input);CX_REQUIRE(encoded);
    auto actual=cp::decode_model<Message>(encoded->bytes());CX_REQUIRE(actual);
    CX_CHECK(actual->count==17);CX_CHECK(actual->name=="owned-text");
    const auto bytes=encoded->bytes();CX_REQUIRE(bytes.size()>1);
    auto truncated=cp::decode_model<Message>(bytes.first(bytes.size()-1));
    CX_CHECK(!truncated);
    const auto wire_bytes=encoded->size();
    // The decoder owns its result independently of the input buffer.
    encoded = cx::Buffer{};
    CX_CHECK(actual->count==17);CX_CHECK(actual->name=="owned-text");
    std::cout << "typed:" << actual->count << "," << actual->name
              << ";wire-bytes:" << wire_bytes << ";";
}
CX_TEST("capnp", "dynamic_schema_and_patch") {
    auto document=schema::describe_nested_descriptor_schema("native_test.capnp",0xcab1e00000000004ULL,{
        {"Message",{{"count",0,{"UInt32",{}},{}},{"name",1,{"Text",{}},{}}}}
    });CX_REQUIRE(document);
    schema::ModelDescription description;description.document=std::move(*document);
    auto layout=schema::layout_document(*description.document);CX_REQUIRE(layout);
    auto input=cx::json::parse(R"({"count":3,"name":"first"})");CX_REQUIRE(input);
    const std::array<std::string_view,1> required{"name"};
    auto material=schema::encode_model_input(*input,description,"Message",required);
    CX_REQUIRE(material.input.accepted());CX_REQUIRE(material.message);
    const std::array<dynamic::PathElement,1> path{std::string("count")};
    auto changed=dynamic::patch(material.message->bytes(),*layout,"Message",path,cx::json::value(42));CX_REQUIRE(changed);
    auto original=cp::decode_model<Message>(material.message->bytes());
    auto decoded=cp::decode_model<Message>(changed->bytes());CX_REQUIRE(original);CX_REQUIRE(decoded);
    CX_CHECK(original->count==3);CX_CHECK(decoded->count==42);CX_CHECK(decoded->name=="first");
    CX_CHECK(original->name=="first");
    std::cout << "input-accepted:" << material.input.accepted()
              << ";old:" << original->count << "," << original->name
              << ";new:" << decoded->count << "," << decoded->name
              << ";original-bytes:" << material.message->size()
              << ";patched-bytes:" << changed->size() << ";";
}
}
int main(int argc,char** argv){return cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr);}
