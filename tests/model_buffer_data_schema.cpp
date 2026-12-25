// SPDX-License-Identifier: Apache-2.0
#include <cx/model.hpp>
#include <cassert>
#include <iostream>
struct Model {
    cx::Buffer payload;
    static constexpr auto cx_fields() {
        return std::tuple{cx::model::field<&Model::payload>("payload").length(1,4)};
    }
};
int main() {
    auto doc=cx::model::schema<Model>();
    const auto& payload=doc.at("properties").at("payload");
    assert(payload.at("type").string()=="array");
    assert(payload.at("minItems").integer()==1 && payload.at("maxItems").integer()==4);
    const auto& items=payload.at("items");
    assert(items.at("type").string()=="integer");
    assert(items.at("minimum").integer()==0 && items.at("maximum").integer()==255);
    std::cout << "PASS model owning Buffer schema octet and length metadata\n";
}
