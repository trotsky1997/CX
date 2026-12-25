#pragma once
#include "parallel.hpp"
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <limits>
#include <mutex>
#include <queue>
#include <stdexcept>
#include <string>

namespace cx {
struct Dispatch {
    size_t downstream = 0;
    int64_t ready = 0, started = 0, finished = 0;
};

// A provider publishes all its outputs before any of its consumers can start.
// Among ready requests, give priority to the longest remaining dependency chain.
// No polling or level barrier. The counters and ready queue share one mutex.
template <class Action>
std::vector<Dispatch> dispatch_graph(const std::vector<std::vector<size_t>> &needs, int requested,
                                     Action action) {
    using Clock = std::chrono::steady_clock;
    const size_t count = needs.size();
    if (!count)
        return {};
    // Dependencies are a relation, not repeated link operands. A duplicate
    // provider for the same node must not inflate its fanout priority.
    auto parents = needs;
    for (auto &list : parents) {
        std::sort(list.begin(), list.end());
        list.erase(std::unique(list.begin(), list.end()), list.end());
    }
    std::vector<Dispatch> times(count);
    std::vector<std::vector<size_t>> consumers(count);
    std::vector<size_t> waiting(count), fanout(count), reversed;
    for (size_t i = 0; i < count; ++i) {
        waiting[i] = parents[i].size();
        for (auto p : parents[i]) {
            if (p >= count)
                throw std::out_of_range("dispatch graph action " + std::to_string(i) +
                                        " references missing prerequisite " + std::to_string(p));
            consumers[p].push_back(i);
        }
    }
    for (size_t i = 0; i < count; ++i)
        if (!(fanout[i] = consumers[i].size()))
            reversed.push_back(i);
    for (size_t n = 0; n < reversed.size(); ++n) {
        auto v = reversed[n];
        for (auto p : parents[v]) {
            times[p].downstream = std::max(times[p].downstream, times[v].downstream + 1);
            if (!--fanout[p])
                reversed.push_back(p);
        }
    }
    if (reversed.size() != count) {
        // A node left after the reverse topological pass has an unresolved
        // consumer. Follow only these edges until encountering a repeated
        // node, then report the closed cycle, not its acyclic ancestors.
        auto current = static_cast<size_t>(std::find_if(fanout.begin(), fanout.end(),
            [](size_t n) { return n != 0; }) - fanout.begin());
        std::vector<size_t> walk, seen(count, count);
        while (seen[current] == count) {
            seen[current] = walk.size();
            walk.push_back(current);
            current = *std::find_if(consumers[current].begin(), consumers[current].end(),
                [&](size_t next) { return fanout[next] != 0; });
        }
        std::string message = "cycle in dispatch graph: ";
        for (size_t i = seen[current]; i < walk.size(); ++i)
            message += std::to_string(walk[i]) + " -> ";
        message += std::to_string(current);
        throw std::logic_error(message);
    }
    auto lower_priority = [&](size_t a, size_t b) {
        if (times[a].downstream != times[b].downstream)
            return times[a].downstream < times[b].downstream;
        if (consumers[a].size() != consumers[b].size())
            return consumers[a].size() < consumers[b].size();
        return a > b;
    };
    reversed.clear();
    std::priority_queue<size_t, std::vector<size_t>, decltype(lower_priority)> ready(
        lower_priority, std::move(reversed));
    for (size_t i = 0; i < count; ++i)
        if (!waiting[i])
            ready.push(i);

    std::mutex mutex;
    std::condition_variable changed;
    size_t remaining = count;
    bool cancelled = false;
    std::vector<std::exception_ptr> errors(count);
    auto begin = Clock::now();
    auto elapsed = [&] {
        return std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - begin).count();
    };
    auto run = [&] {
        std::unique_lock lock(mutex);
        for (;;) {
            changed.wait(lock, [&] { return cancelled || !remaining || !ready.empty(); });
            if (cancelled || !remaining)
                return;
            auto v = ready.top();
            ready.pop();
            times[v].started = elapsed();
            lock.unlock();
            try {
                action(v);
            } catch (...) {
                lock.lock();
                errors[v] = std::current_exception();
                cancelled = true;
                changed.notify_all();
                return;
            }
            lock.lock();
            times[v].finished = elapsed();
            --remaining;
            for (auto next : consumers[v])
                if (!--waiting[next]) {
                    times[next].ready = times[v].finished;
                    ready.push(next);
                }
            if (!remaining || !ready.empty())
                changed.notify_all();
        }
    };
    // Use the ABI-backed worker launcher so automatic dispatch nested in
    // a graph action inherits the runtime's active-worker budget. The caller
    // participates and every worker is joined before returning.
    parallel_for(job_budget(count, requested), requested, [&](size_t) { run(); });
    for (const auto &error : errors)
        if (error)
            std::rethrow_exception(error);
    return times;
}
} // namespace cx
