// SPDX-License-Identifier: Apache-2.0
#include "ready.hpp"
#include <atomic>
#include <cassert>
#include <stdexcept>
#include <thread>
#include <vector>

int main() {
    using namespace cx;
    std::atomic<unsigned> outer{0}, inner{0};
    dispatch_graph({{}, {}, {0, 1}}, 2, [&](std::size_t index) {
        // Even with explicit outer concurrency, automatic nested work
        // must inherit this worker's active flag.
        assert(job_budget(99, 0) == 1);
        assert(job_budget(99, 2) == 2);
        const auto owner = std::this_thread::get_id();
        parallel_for(4, 0, [&](std::size_t) {
            assert(std::this_thread::get_id() == owner);
            ++inner;
        });
        if (index < 2) ++outer;
        else assert(outer.load() == 2);
    });
    assert(outer == 2 && inner == 12);

    std::vector<std::size_t> invoked;
    bool propagated = false;
    try {
        dispatch_graph({{}, {0}, {1}}, 1, [&](std::size_t index) {
            invoked.push_back(index);
            if (index == 1) throw std::runtime_error("action failed");
        });
    } catch (const std::runtime_error& error) {
        propagated = std::string(error.what()) == "action failed";
    }
    assert(propagated);
    assert((invoked == std::vector<std::size_t>{0, 1}));
    assert(job_budget(99, 2) == 2);
}
