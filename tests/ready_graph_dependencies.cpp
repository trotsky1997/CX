// SPDX-License-Identifier: Apache-2.0
#include "ready.hpp"
#include <atomic>
#include <cassert>
#include <stdexcept>
#include <vector>

int main() {
    using namespace cx;
    std::vector<std::size_t> order;
    auto run = [&](const std::vector<std::vector<std::size_t>>& needs) {
        order.clear();
        return dispatch_graph(needs, 1, [&](std::size_t id) { order.push_back(id); });
    };
    auto duplicate = run({{}, {}, {0}, {1, 1, 1}});
    assert((order == std::vector<std::size_t>{0, 1, 2, 3}));
    assert(duplicate[0].downstream == 1 && duplicate[1].downstream == 1);
    run({{}, {}, {0}, {1}, {1}});
    assert((order == std::vector<std::size_t>{1, 0, 2, 3, 4}));

    std::atomic<bool> one = false, two = false, consumed = false;
    dispatch_graph({{}, {}, {0, 1, 0}}, 2, [&](std::size_t id) {
        if (id == 0) one.store(true);
        else if (id == 1) two.store(true);
        else {
            assert(one.load() && two.load());
            assert(!consumed.exchange(true));
        }
    });
    assert(one && two && consumed);
    bool invalid = false;
    try { (void)run({{1}}); }
    catch (const std::out_of_range& error) {
        invalid = std::string(error.what()) == "dispatch graph action 0 references missing prerequisite 1";
    }
    assert(invalid && order.empty());
    bool cycle = false;
    try { (void)run({{1}, {0, 0}}); }
    catch (const std::logic_error& error) {
        cycle = std::string(error.what()) == "cycle in dispatch graph: 0 -> 1 -> 0";
    }
    assert(cycle && order.empty());
    cycle = false;
    try { (void)run({{}, {0, 2}, {1}, {}}); }
    catch (const std::logic_error& error) {
        // Node 0 leads to the cycle but is not part of the cycle.
        cycle = std::string(error.what()) == "cycle in dispatch graph: 1 -> 2 -> 1";
    }
    assert(cycle && order.empty());
    cycle = false;
    try { (void)run({{}, {1}}); }
    catch (const std::logic_error& error) {
        cycle = std::string(error.what()) == "cycle in dispatch graph: 1 -> 1";
    }
    assert(cycle && order.empty());

    std::atomic<bool> failed_consumer = false;
    bool action_error = false;
    try {
        dispatch_graph({{}, {}, {0}, {1}}, 2, [&](std::size_t id) {
            if (id == 0) throw std::runtime_error("fixture prerequisite failed");
            if (id == 2) failed_consumer = true;
        });
    } catch (const std::runtime_error& error) {
        action_error = std::string(error.what()) == "fixture prerequisite failed";
    }
    assert(action_error && !failed_consumer);
}
