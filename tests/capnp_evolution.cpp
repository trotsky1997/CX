// SPDX-License-Identifier: Apache-2.0
#include "../support/cx/model/capnp_evolution.hpp"
#include <cassert>

using namespace cx::model::capnp::schema;

void capnp_evolution_source_cases() {
    constexpr auto before=R"(@0xabc;
struct Item { value @0 :UInt32 = 1; old @1 :Text; }
enum Mode { off @0; on @1; }
struct Outer { child @0 :UInt32; struct Inner { x @0 :Bool; } }
)";
    constexpr auto after=R"(@0xabc;
struct Item { value @0 :UInt64 = 2; fresh @2 :Text; }
enum Mode { disabled @0; on @1; idle @2; }
struct Outer { child @0 :UInt32; struct Inner { x @0 :Text; y @1 :Bool; } }
)";
    auto old_schema=parse(before); auto new_schema=parse(after);
    assert(old_schema && new_schema);
    const auto report=compare(*old_schema,*new_schema);
    assert(!report.changes.empty());
}
