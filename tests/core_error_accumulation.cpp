// SPDX-License-Identifier: Apache-2.0
#include <cassert>
#include <string>
#include <expected>
#include <utility>
#include <iostream>
#ifdef CX_CORE_MODULE_SIDE
import cx.core;
#else
#include <cx/core/error_accumulation.hpp>
#endif

int main() {
    cx::ErrorAccumulator errors;
    cx::Result<int> good = 7;
    cx::Result<int> bad = std::unexpected(cx::Error::overflow(cx::CoreOperation::try_add));

    assert(errors.add_result("profile.age", good));
    assert(errors.size() == 0);
    assert(errors.add_result("profile.score", bad));
    assert(errors.add("profile.name", cx::Error::out_of_range()));

    auto contextual = cx::with_context(cx::Error::division_by_zero(),
                                       {cx::ContextKey::item_index, 3});
    assert(errors.add("profile.score", std::move(contextual)));

    const auto& collected = errors.errors();
    assert(collected.size() == 3);
    assert(collected[0].path == "profile.name");
    assert(collected[1].path == "profile.score");
    assert(collected[1].error.cause().kind() == cx::ErrorCode::overflow);
    assert(collected[2].path == "profile.score");
    assert(collected[2].error.cause().kind() == cx::ErrorCode::division_by_zero);
    assert(collected[2].error.frames().size() == 1);
    assert(collected[2].error.frames()[0] ==
           (cx::ContextEntry{cx::ContextKey::item_index, 3}));

    cx::ErrorAccumulator limited(1);
    assert(limited.add("z", cx::Error::overflow()));
    assert(!limited.add("a", cx::Error::out_of_range()));
    assert(limited.size() == 1);
    assert(limited.errors()[0].path == "z");

    cx::ErrorAccumulator owned(3);
    std::string path = "b";
    assert(owned.add(path, cx::Error::overflow()));
    path.assign("modified");
    assert(owned.add("a", cx::Error::out_of_range()));
    assert(owned.errors()[1].path == "b");
    assert(owned.add("b", cx::Error::division_by_zero()));
    assert(!owned.add("b", cx::Error::out_of_range()));
    const auto& sorted_again = owned.errors();
    assert(sorted_again.size() == 3);
    assert(sorted_again[0].path == "a");
    assert(sorted_again[1].path == "b");
    assert(sorted_again[2].path == "b");
    assert(sorted_again[1].error.cause().kind() == cx::ErrorCode::overflow);
    assert(sorted_again[2].error.cause().kind() == cx::ErrorCode::division_by_zero);

    cx::ErrorAccumulator zero(0);
    assert(zero.add_result("ok", good));
    assert(!zero.add_result("bad", bad));
    assert(zero.empty() && zero.limit() == 0);
    zero.clear();
    assert(!zero.add("bad", cx::Error::overflow()));

    limited.clear();
    assert(limited.empty());
    std::cout<<"instrumentation: owned caller path survives mutation, stable same-path ordering and bounded Result accumulation\n";
}
