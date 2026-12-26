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
enum class DispatchState {pending,ready,running,succeeded,failed,skipped};
struct Dispatch {
    size_t downstream = 0;
    int64_t ready = -1, started = -1, finished = -1;
    size_t startOrdinal=0,finishOrdinal=0;
    DispatchState state=DispatchState::pending;
};
// Only a caller requesting the actual observation pays for retained trace
// records. Worker loops count callback entries, not distinct OS threads.
struct DispatchReport {
    int requestedJobs=0;
    size_t plannedActions=0,dependencyEdges=0,effectiveJobs=0,workerLoops=0,
        peakActive=0,started=0,succeeded=0,failed=0,skipped=0,readyPushes=0,readyPops=0;
    int64_t elapsedUs=0,failureObservedUs=-1;
    size_t failureOrdinal=0;
    bool runtimeFailed=false;
    std::vector<Dispatch> actions;
};

// A provider publishes all its outputs before any of its consumers can start.
// Among ready requests, give priority to the longest remaining dependency chain.
// No polling or level barrier. The counters and ready queue share one mutex.
template <class Action>
std::vector<Dispatch> dispatch_graph(const std::vector<std::vector<size_t>> &needs, int requested,
                                     Action action,DispatchReport* observation=nullptr) {
    using Clock = std::chrono::steady_clock;
    const size_t count=needs.size();
    if(observation) {
        *observation=DispatchReport{};
        observation->requestedJobs=requested;
        observation->plannedActions=count;
        if(count>4097)throw std::length_error("package dispatch action budget exceeded (4097)");
        size_t occurrences=0;
        for(const auto& parents:needs) {
            if(parents.size()>65537-occurrences)
                throw std::length_error("package dispatch edge budget exceeded (65537)");
            occurrences+=parents.size();
        }
    }
    if(!count)return {};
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
        waiting[i]=parents[i].size();
        if(observation)observation->dependencyEdges+=waiting[i];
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
    for(size_t i=0;i<count;++i) {
        if(!waiting[i]) {
            ready.push(i);
            times[i].ready=0;
            times[i].state=DispatchState::ready;
            if(observation)++observation->readyPushes;
        }
    }

    std::mutex mutex;
    std::condition_variable changed;
    size_t remaining=count,active=0,eventOrdinal=0;
    bool cancelled=false;
    std::vector<std::exception_ptr> errors(count);
    auto begin = Clock::now();
    auto elapsed = [&] {
        return std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - begin).count();
    };
    auto run = [&] {
        std::unique_lock lock(mutex);
        if(observation)++observation->workerLoops;
        for (;;) {
            changed.wait(lock, [&] { return cancelled || !remaining || !ready.empty(); });
            if (cancelled || !remaining)
                return;
            auto v = ready.top();
            ready.pop();
            times[v].started=elapsed();
            times[v].state=DispatchState::running;
            if(observation) {
                times[v].startOrdinal=++eventOrdinal;
                ++active;
                ++observation->started;
                ++observation->readyPops;
                observation->peakActive=std::max(observation->peakActive,active);
            }
            lock.unlock();
            try {
                action(v);
            } catch (...) {
                lock.lock();
                errors[v]=std::current_exception();
                times[v].finished=elapsed();
                times[v].state=DispatchState::failed;
                if(observation) {
                    times[v].finishOrdinal=++eventOrdinal;
                    --active;
                    ++observation->failed;
                    if(!cancelled) {
                        observation->failureObservedUs=times[v].finished;
                        observation->failureOrdinal=times[v].finishOrdinal;
                    }
                }
                --remaining;
                cancelled=true;
                changed.notify_all();
                return;
            }
            lock.lock();
            times[v].finished=elapsed();
            times[v].state=DispatchState::succeeded;
            if(observation) {
                times[v].finishOrdinal=++eventOrdinal;
                --active;
                ++observation->succeeded;
            }
            --remaining;
            // An already active action can finish after cancellation. No new
            // readiness is published once a failure has been observed.
            if(!cancelled)for(auto next:consumers[v]) {
                if(!--waiting[next]) {
                    times[next].ready=times[v].finished;
                    times[next].state=DispatchState::ready;
                    ready.push(next);
                    if(observation)++observation->readyPushes;
                }
            }
            if (!remaining || !ready.empty())
                changed.notify_all();
        }
    };
    // Use the ABI-backed worker launcher so automatic dispatch nested in
    // a graph action inherits the runtime's active-worker budget. The caller
    // participates and every worker is joined before returning.
    const auto budget=job_budget(count,requested);
    const auto effective=observation?std::min<size_t>(budget,256):budget;
    if(observation)observation->effectiveJobs=effective;
    std::exception_ptr runtime_error;
    try {
        parallel_for(effective,observation&&requested>256?256:requested,[&](size_t){run();});
    } catch(...) {
        runtime_error=std::current_exception();
    }
    if(!runtime_error&&!cancelled&&remaining)
        runtime_error=std::make_exception_ptr(std::runtime_error("dispatch worker launcher returned with unfinished actions"));
    if(observation) {
        // The ABI launcher has returned only after joining its workers.
        // Skipped includes both previously ready and never-ready actions.
        observation->runtimeFailed=bool(runtime_error);
        for(auto& item:times) {
            if(item.state==DispatchState::pending||item.state==DispatchState::ready) {
                item.state=DispatchState::skipped;
                ++observation->skipped;
            }
        }
        observation->elapsedUs=elapsed();
        observation->actions=times;
    }
    if(runtime_error)std::rethrow_exception(runtime_error);
    for(const auto& error:errors)if(error)std::rethrow_exception(error);
    return times;
}
} // namespace cx
