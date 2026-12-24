#include <cx/async/executor.hpp>
#include <cx/async/job_group.hpp>

#include <iostream>
#include <stop_token>
#include <utility>

int main() {
    auto created_exec = cx::async::Executor::create(2, 4);
    if (!created_exec) return 1;
    auto executor = std::move(*created_exec);

    auto created_group = cx::async::JobGroup::create(*executor, 4);
    if (!created_group) return 1;
    auto group = std::move(*created_group);

    auto first = group->spawn([](std::stop_token) { return 21 * 2; });
    auto second = group->spawn([](std::stop_token stop) {
        return stop.stop_requested() ? -1 : 6 * 7;
    });
    if (!first || !second) return 1;

    if (!group->join()) return 1;

    std::cout << first->get() << '\n' << second->get() << '\n';

    group.reset();
    return executor->shutdown() ? 0 : 1;
}
