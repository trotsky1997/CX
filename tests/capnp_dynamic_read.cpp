// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_dynamic_read.hpp>
#include <cassert>

namespace schema = cx::model::capnp::schema;
namespace dyn = cx::model::capnp::dynamic;
namespace json = cx::json;

int main() {
    auto doc = schema::parse(R"(@0xded1c0decafef00d;
        enum Mood { calm @0; busy @1; }
        struct Child { count @0 :Int32 = -7; }
        struct Example {
            id @0 :UInt64;
            title @1 :Text = "untitled";
            items @2 :List(Child);
            bytes @3 :Data;
            mood @4 :Mood = busy;
            union { quiet @5 :Void; active @6 :Bool; }
        })");
    assert(doc);
    auto layout = schema::layout_document(*doc);
    assert(layout);
    auto input = json::parse(R"({"id":18446744073709551615,"items":[{"count":-2},{}],"bytes":[0,255],"active":true})");
    assert(input);
    auto encoded = dyn::encode(*input, *layout, "Example");
    assert(encoded);
    auto decoded = dyn::decode(encoded->bytes(), *layout, "Example");
    assert(decoded);
    assert(decoded->at("id").as<std::uint64_t>() == UINT64_MAX);
    assert(decoded->at("title").string() == "untitled");
    assert(decoded->at("mood").string() == "busy");
    assert(decoded->at("items").at(0).at("count").integer() == -2);
    assert(decoded->at("items").at(1).at("count").integer() == -7);
    assert(decoded->at("bytes").at(1).integer() == 255);
    assert(decoded->at("active").as<bool>());
    assert(!decoded->as<json::object>().contains("quiet"));
    dyn::Options limited;
    limited.max_values = 2;
    auto excess = dyn::decode(encoded->bytes(), *layout, "Example", limited);
    assert(!excess && excess.error().code == dyn::ErrorCode::limit);
    assert(!dyn::decode(encoded->bytes(), *layout, "Missing"));
}

