#include "../support/cx/gpui/state.hpp"

#include <cassert>
#include <stdexcept>
#include <utility>
#include <vector>

using cx::gpui::State;
using cx::gpui::Subscription;

int main() {
    {
        State<int> state(4);
        assert(state.get() == 4);
        auto subscription = state.subscribe([](const int&) {});
        state.set(7);
        assert(state.get() == 7);
        state.update([](int& value) { value += 5; });
        assert(state.get() == 12);
        subscription.reset();
        assert(!subscription);
    }

    {
        State<int> state(0);
        int calls = 0;
        auto original = state.subscribe([&](const int&) { ++calls; });
        Subscription moved(std::move(original));
        assert(!original);
        state.set(1);
        assert(calls == 1);
        moved.reset();
        state.set(2);
        assert(calls == 1);
    }

    {
        State<int> state(0);
        std::vector<int> seen;
        auto subscription = state.subscribe([&](const int& value) {
            seen.push_back(value);
            if (value == 1) {
                state.set(2);
                state.set(3);
            }
        });
        state.set(1);
        assert((seen == std::vector<int>{1, 2, 3}));
        assert(state.get() == 3);
    }

    {
        State<int> state(0);
        std::vector<int> seen;
        Subscription second;
        auto first = state.subscribe([&](const int& value) {
            seen.push_back(value * 10 + 1);
            second.reset();
            second = state.subscribe([&](const int& nested) {
                seen.push_back(nested * 10 + 3);
            });
        });
        second = state.subscribe([&](const int& value) { seen.push_back(value * 10 + 2); });
        state.set(1);
        assert((seen == std::vector<int>{11}));
        state.set(2);
        assert((seen == std::vector<int>{11, 21, 23}));
        (void)first;
    }

    {
        Subscription handle;
        {
            State<int> state(0);
            handle = state.subscribe([](const int&) {});
        }
        handle.reset();
        assert(!handle);
    }

    {
        State<int> state(0);
        auto throwing = state.subscribe([](const int&) { throw std::runtime_error("callback"); });
        bool threw = false;
        try {
            state.set(9);
        } catch (const std::runtime_error&) {
            threw = true;
        }
        assert(threw);
        assert(state.get() == 9);
        (void)throwing;
    }

    {
        struct NonDefault {
            explicit NonDefault(int n) : value(n) {}
            int value;
        };
        State<NonDefault> state(NonDefault{8});
        assert(state.get().value == 8);
        state.update([](NonDefault& value) { value.value += 1; });
        assert(state.get().value == 9);
    }
}
