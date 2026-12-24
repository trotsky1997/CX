// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_schema_tools.hpp>
#include <cx/model/capnp_dynamic_path.hpp>
#include <array>
#include <cassert>
#include <iostream>

namespace schema = cx::model::capnp::schema;
namespace dynamic = cx::model::capnp::dynamic;

int main() {
    auto document = schema::parse(R"(@0xb3c0e9a47d812f65;
      struct Child { count @0 :Int32 = -7; name @1 :Text = "child"; }
      struct Root {
        title @0 :Text;
        items @1 :List(Child);
        union { quiet @2 :Void; selected @3 :Child; }
      }
    )");
    if(!document)std::cerr<<document.error().message<<'\n';
    assert(document);
    auto layout = schema::layout_document(*document);
    assert(layout);
    auto input = cx::json::parse(R"({"title":"sample","items":[{"count":1},{"count":2}],"quiet":null})");
    assert(input);
    auto message = dynamic::encode(*input, *layout, "Root");
    assert(message);

    const std::array<dynamic::PathElement, 3> count_path{
        std::string("items"), std::size_t(1), std::string("count")};
    auto count = dynamic::query(message->bytes(), *layout, "Root", count_path);
    assert(count && count->integer() == 2);

    const std::array<dynamic::PathElement, 2> range_path{
        std::string("items"), std::size_t(2)};
    auto range = dynamic::query(message->bytes(), *layout, "Root", range_path);
    assert(!range && range.error().code == dynamic::PathErrorCode::out_of_range);
    assert(range.error().element == 1);

    const std::array<dynamic::PathElement, 1> inactive{std::string("selected")};
    auto missing = dynamic::query(message->bytes(), *layout, "Root", inactive);
    assert(!missing && missing.error().code == dynamic::PathErrorCode::unknown_field);

    const std::array<dynamic::PathElement, 2> wrong_kind{
        std::string("title"), std::size_t(0)};
    auto wrong = dynamic::query(message->bytes(), *layout, "Root", wrong_kind);
    assert(!wrong && wrong.error().code == dynamic::PathErrorCode::wrong_kind);

    auto root = dynamic::query(message->bytes(), *layout, "Root", {});
    assert(root && root->at("title").string() == "sample");

    auto active_input = cx::json::parse(R"({"title":"active","items":[],"selected":{"count":42}})");
    assert(active_input);
    auto active_message = dynamic::encode(*active_input, *layout, "Root");
    assert(active_message);
    const std::array<dynamic::PathElement, 2> active_path{
        std::string("selected"), std::string("count")};
    auto active = dynamic::query(active_message->bytes(), *layout, "Root", active_path);
    assert(active && active->integer() == 42);
}
