#include <cx/async/executor.hpp>

#include <iostream>
#include <stop_token>
#include <utility>

int main() {
    auto created = cx::async::Executor::create(2, 4);
    if (!created) return 1;
    auto executor = std::move(*created);

    auto first = executor->try_submit([](std::stop_token) { return 21 * 2; });
    auto second = executor->try_submit([](std::stop_token stop) {
        if (stop.stop_requested()) return -1;
        return 6 * 7;
    });
    if (!first || !second) return 1;

    std::cout << first->get() << '\n' << second->get() << '\n';
    return executor->shutdown() ? 0 : 1;
}
