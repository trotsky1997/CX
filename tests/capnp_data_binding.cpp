// SPDX-License-Identifier: Apache-2.0
#include <cx/gpui_model.hpp>
#include <array>
#include <cassert>
#include <optional>
#include <ranges>

namespace cap=cx::model::capnp;
namespace dyn=cap::dynamic;
struct Fixture {
    cap::schema::LayoutDocument layout;
    cx::Buffer bytes;
};
Fixture fixture() {
    auto schema=cap::schema::parse(R"(@0xded1c0decafef00d;
      struct Profile { name @0 :Text; age @1 :UInt16; }
      struct Person { profile @0 :Profile; note @1 :Text; ticks @2 :UInt64; active @3 :Bool; }
    )");
    assert(schema);
    auto layout=cap::schema::layout_document(*schema); assert(layout);
    auto data=cx::json::parse(R"({"profile":{"name":"Ada","age":37},"note":"keep","ticks":1,"active":true})");
    assert(data);
    auto bytes=dyn::encode(*data,*layout,"Person"); assert(bytes);
    return {std::move(*layout),std::move(*bytes)};
}
int main() {
    using cx::gpui::CapnpDataBinding;
    auto input=fixture();
    CapnpDataBinding name(input.bytes.bytes(),input.layout,"Person",{std::string("profile"),std::string("name")});
    assert(!name.initial_error() && name.state().get()=="Ada");
    auto raw=input.bytes.clone();
    unsigned notices=0;
    auto observer=name.state().subscribe([&](const std::string&) { ++notices; });
    assert(name.edit("Grace"));
    assert(notices==1 && name.state().get()=="Grace");
    auto decoded=dyn::decode(name.message(),input.layout,"Person"); assert(decoded);
    assert(decoded->at("profile").at("name").string()=="Grace" && decoded->at("note").string()=="keep");
    assert(std::ranges::equal(raw.bytes(),input.bytes.bytes()));
    CapnpDataBinding age(name.message(),input.layout,"Person",{std::string("profile"),std::string("age")});
    assert(age.edit("42"));
    auto before=cx::Buffer::copy(age.message());
    assert(!age.edit("forty-two"));
    assert(!age.edit("70000"));
    assert(age.state().get()=="42" && std::ranges::equal(before.bytes(),age.message()));
    auto problem=age.edit("-1");
    assert(!problem && problem.error().path=="Person.profile.age");
    CapnpDataBinding ticks(input.bytes.bytes(),input.layout,"Person",{std::string("ticks")});
    assert(ticks.edit("18446744073709551615"));
    assert(ticks.state().get()=="18446744073709551615");
    assert(!ticks.edit("18446744073709551616"));
    CapnpDataBinding missing(input.bytes.bytes(),input.layout,"Person",{std::string("absent")});
    assert(missing.initial_error() && !missing.edit("x"));
    CapnpDataBinding subtree(input.bytes.bytes(),input.layout,"Person",{std::string("profile")});
    assert(subtree.initial_error() && !subtree.edit("{}"));
    std::optional<cx::gpui::ModelBinding<std::string>> retained;
    cx::gpui::Subscription retained_observer;
    unsigned changes=0;
    {
        CapnpDataBinding active(input.bytes.bytes(),input.layout,"Person",{std::string("active")});
        retained=active.binding();
        retained_observer=active.state().subscribe([&](const std::string&) { ++changes; });
        assert(retained->load("false"));
        assert(changes==1);
        auto updated=dyn::decode(active.message(),input.layout,"Person");
        assert(updated && !updated->at("active").as<bool>());
    }
    assert(retained->load("true") && changes==2); // Retains State as well as message.
    assert(!retained->load("TRUE") && changes==2);
    assert(retained->save()=="true");
}
