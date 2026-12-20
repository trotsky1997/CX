#pragma once
#include "parallel.hpp"
#include <chrono>
#include <condition_variable>
#include <limits>
#include <mutex>
#include <queue>
#include <stdexcept>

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
    std::vector<Dispatch> times(count);
    std::vector<std::vector<size_t>> consumers(count);
    std::vector<size_t> waiting(count), fanout(count), reversed;
    for (size_t i = 0; i < count; ++i) {
        waiting[i] = needs[i].size();
        for (auto p : needs[i])
            consumers.at(p).push_back(i);
    }
    for (size_t i = 0; i < count; ++i)
        if (!(fanout[i] = consumers[i].size()))
            reversed.push_back(i);
    for (size_t n = 0; n < reversed.size(); ++n) {
        auto v = reversed[n];
        for (auto p : needs[v]) {
            times[p].downstream = std::max(times[p].downstream, times[v].downstream + 1);
            if (!--fanout[p])
                reversed.push_back(p);
        }
    }
    if (reversed.size() != count)
        throw std::logic_error("cycle in dispatch graph");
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
    {
        // The calling thread participates, including at -j1.
        std::vector<std::jthread> workers;
        auto jobs = job_budget(count, requested);
        try {
            for (size_t i = 1; i < jobs; ++i)
                workers.emplace_back(run);
        } catch (...) {
            std::lock_guard lock(mutex);
            cancelled = true;
            changed.notify_all();
            throw;
        }
        run();
    }
    for (const auto &error : errors)
        if (error)
            std::rethrow_exception(error);
    return times;
}
} // namespace cx
