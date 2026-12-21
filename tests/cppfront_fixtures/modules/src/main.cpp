#include "ticket.hpp"
#include <iostream>
#include <type_traits>
#include <utility>
import relay.api;

static_assert(std::is_same_v<decltype(identity(std::declval<int&>())), int&>);
static_assert(std::is_same_v<decltype(identity(std::declval<const int&>())), const int&>);
static_assert(std::is_same_v<decltype(identity(std::declval<int&&>())), int&&>);
static_assert(std::is_same_v<decltype(&update<int>), int (*)(int&)>);

int main() {
    int local = 40;
    const int stable = 40;
    if (route(local) != 41 || local != 41) return 1;
    if (route(stable) != 42 || route(39) != 42) return 2;
    if (update(identity(local)) != 42 || local != 42) return 3;

    auto marker = trace();
    auto handle = acquire(marker);
    if (active(marker) != 1) return 9;
    if (observe(identity(std::move(handle))) != 42 || observe(handle) != 42) return 10;
    if (transfer(std::move(handle), false) != 42 || active(marker) != 0) return 4;
    try {
        (void)transfer(acquire(marker), true);
        return 5;
    } catch (int code) {
        if (code != 42 || active(marker) != 0) return 6;
    }
    try {
        (void)raise(acquire(marker));
        return 7;
    } catch (int code) {
        if (code != 42 || active(marker) != 0) return 8;
    }
    std::cout << "template relay " << stamp(41) << '\n';
}
