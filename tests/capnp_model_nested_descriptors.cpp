// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_model_nested_descriptors.hpp>
#include <cx/model/capnp_dynamic_read.hpp>

#include <cassert>
#include <string>
#include <vector>

using namespace cx::model::capnp::schema;

int main() {
    NestedDescriptorModel child{"Child", {
        {"label", 0, Type{"Text", {}}, {}},
        {"count", 1, Type{"UInt32", {}}, {}}
    }};
    NestedDescriptorModel parent{"Parent", {
        {"child", 0, Type{"Child", {}}, {}},
        {"children", 1, Type{"List", {Type{"Child", {}}}}, {}}
    }};
    auto result = emit_nested_descriptor_schema("nested", 0xabcddcba12345678ULL,
                                                std::vector<NestedDescriptorModel>{child, parent});
    assert(result);
    assert(result->find("struct Child") != std::string::npos);
    assert(result->find("struct Parent") != std::string::npos);
    assert(result->find("children @1 :List(Child)") != std::string::npos);
    auto document=describe_nested_descriptor_schema("nested.capnp",0xabcddcba12345678ULL,{child,parent});
    assert(document);auto layout=layout_document(*document);assert(layout);
    auto input=cx::json::parse(R"({"child":{"label":"one","count":7},"children":[{"label":"two","count":8}]})");
    assert(input);auto bytes=cx::model::capnp::dynamic::encode(*input,*layout,"Parent");assert(bytes);
    auto decoded=cx::model::capnp::dynamic::decode(bytes->bytes(),*layout,"Parent");assert(decoded);
    assert(decoded->at("child").at("count").integer()==7&&decoded->at("children").at(0).at("label").string()=="two");

    auto duplicate = emit_nested_descriptor_schema("nested", 1, {child, child});
    assert(!duplicate && !duplicate.error().errors.empty());
    auto unknown = emit_nested_descriptor_schema("nested", 1,
        {NestedDescriptorModel{"Parent", {{"missing", 0, Type{"Absent", {}}, {}}}}});
    assert(!unknown && !unknown.error().errors.empty());
}
