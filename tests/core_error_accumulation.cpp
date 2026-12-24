// SPDX-License-Identifier: Apache-2.0
#include <cx/core/error_accumulation.hpp>

#include <cassert>
#include <string>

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

    limited.clear();
    assert(limited.empty());
}
