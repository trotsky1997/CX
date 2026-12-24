// SPDX-License-Identifier: Apache-2.0
#include "../support/cx/model/capnp_questions.hpp"

#include <cassert>
#include <cstddef>
#include <string>
#include <vector>

using cx::Buffer;
using cx::Bytes;
using cx::model::capnp::rpc::QuestionState;
using cx::model::capnp::rpc::Questions;

static Buffer bytes(std::size_t size, std::byte value = std::byte{0x2a}) {
    auto result = Buffer::with_size(size);
    for (auto &byte : result.bytes())
        byte = value;
    return result;
}

int main() {
    Questions questions(3, 4);
    std::vector<QuestionState> observed;
    auto first = questions.create([&](auto, auto state) { observed.push_back(state); });
    auto second = questions.create([&](auto id, auto state) {
        observed.push_back(state);
        assert(questions.state(id) == state); // Callback can reenter.
    });
    assert(first && second && *first < *second);
    assert(!questions.create());

    assert(questions.fulfill(*first, bytes(4)));
    assert(!questions.fulfill(*first, bytes(1))); // Stale completion.
    assert(questions.state(*first) == QuestionState::fulfilled);
    auto result = questions.take(*first);
    assert(result && result->state == QuestionState::fulfilled);
    auto owned = std::move(*result).take_buffer();
    assert(owned.size() == 4);
    assert(!questions.state(*first)); // Taking removes terminal entry.

    assert(questions.reject(*second, "remote failure"));
    auto failure = questions.take(*second);
    assert(failure && failure->state == QuestionState::rejected);
    assert(std::move(*failure).take_error() == "remote failure");
    assert(observed.size() == 2);

    auto over_budget = questions.create();
    assert(over_budget && !questions.fulfill(*over_budget, bytes(5)));
    assert(questions.state(*over_budget) == QuestionState::pending);
    assert(questions.cancel(*over_budget));
    assert(!questions.cancel(*over_budget));
    assert(questions.state(*over_budget) == QuestionState::cancelled);
    assert(!questions.take(*over_budget));

    auto pending = questions.create();
    auto completed = questions.create();
    assert(pending && completed);
    assert(questions.reject(*completed, "done"));
    questions.close();
    assert(questions.state(*pending) == QuestionState::cancelled);
    assert(questions.state(*completed) == QuestionState::rejected);
    assert(!questions.create());
    assert(!questions.fulfill(*pending, bytes(0)));
    assert(questions.pending() == 0);
}
