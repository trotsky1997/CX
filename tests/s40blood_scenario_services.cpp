// SPDX-License-Identifier: Apache-2.0
#include "scenario_observation.hpp"

namespace {
using namespace cx;
using namespace cx::scenario_observation;
using namespace cx::services;
using namespace std::chrono;

struct FixedClock {
    bool wall_failed = false;
    int failed_tick = 0, ticks = 0;
    long long stop_us = 3250;

    WallReading wall_now() {
        if (wall_failed)
            return std::unexpected(ClockError{"wall unavailable"});
        return system_clock::time_point(milliseconds(1700100200123LL));
    }
    MonotonicReading monotonic_now() {
        if (++ticks == failed_tick)
            return std::unexpected(ClockError{"tick unavailable"});
        return steady_clock::time_point(microseconds(ticks == 1 ? 2000 : stop_us));
    }
};

struct MemoryFiles {
    std::map<Path, string> contents;
    bool full = false;
    WriteResult write(const Path &path, const string &data) {
        if (full)
            return std::unexpected(FileError{"write", "out of space"});
        contents[path] = data;
        return {};
    }
    ReadResult read(const Path &path) {
        auto it = contents.find(path);
        if (it == contents.end())
            return std::unexpected(FileError{"read", "missing file"});
        return it->second;
    }
};

struct TickOnly {
    MonotonicReading monotonic_now();
};
struct NoErrorChannel {
    void write(const Path &, const string &);
    string read(const Path &);
};
static_assert(MonotonicClock<TickOnly>);
static_assert(!ObservationClock<TickOnly>);
static_assert(!Writer<NoErrorChannel>);
static_assert(!Reader<NoErrorChannel>);
static_assert(ObservationClock<SystemClock>);
static_assert(Writer<Disk> && Reader<Disk>);

using Session = Recorder<FixedClock, MemoryFiles>;

template<class Action>
bool rejected(Action run, const string &code, const string &message) {
    try {
        run();
    } catch (const internal::Failure &failure) {
        return failure.code == code && failure.what() == message;
    }
    return false;
}

int check() {
    FixedClock clock;
    MemoryFiles files;
    const Path path = "history/observation.json";
    Json evidence = Json::object();
    int calls = 0;
    auto job = [&] {
        ++calls;
        return internal::ProcessResult{3, "partial", "failed"};
    };
    if (!rejected([&] { Session missing(nullptr, &files); }, "scenario", "missing observation clock") ||
        !rejected([&] { Session missing(&clock, nullptr); }, "scenario", "missing scenario file writer") ||
        !rejected([&] { load<MemoryFiles>(nullptr, path); }, "scenario", "missing scenario file reader"))
        return 1;
    Session session(&clock, &files);
    clock.wall_failed = true;
    if (!rejected([&] { (void)session.measure(evidence, job); }, "scenario", "wall unavailable"))
        return 2;
    clock.wall_failed = false;
    clock.failed_tick = 1;
    if (!rejected([&] { (void)session.measure(evidence, job); }, "scenario", "tick unavailable") ||
        calls != 0 || !files.contents.empty())
        return 3;

    clock = FixedClock{};
    auto result = session.measure(evidence, job);
    if (calls != 1 || result.status != 3 || result.err != "failed" ||
        evidence.at("unixMs") != 1700100200123LL || evidence.at("elapsedMs") != 1.25)
        return 4;
    evidence["status"] = "failed";
    session.publish(path, evidence);
    if (files.contents.size() != 1 || files.contents.at(path) != evidence.dump(2) + "\n" ||
        load(&files, path) != evidence)
        return 5;
    files.full = true;
    if (!rejected([&] { session.publish(path, Json::object()); }, "write", "out of space") ||
        load(&files, path) != evidence || files.contents.size() != 1)
        return 6;
    if (!rejected([&] { load(&files, "missing.json"); }, "read", "missing file"))
        return 7;

    clock = FixedClock{};
    clock.failed_tick = 2;
    Json incomplete = Json::object();
    if (!rejected([&] { (void)session.measure(incomplete, job); }, "scenario", "tick unavailable") ||
        calls != 2 || incomplete.contains("elapsedMs"))
        return 8;
    clock = FixedClock{};
    clock.stop_us = 1999;
    if (!rejected([&] { (void)session.measure(incomplete, job); }, "scenario",
                  "monotonic clock moved backwards") || calls != 3 || incomplete.contains("elapsedMs"))
        return 9;

    SystemClock real;
    auto before = real.monotonic_now();
    auto wall = real.wall_now();
    auto after = real.monotonic_now();
    if (!before || !wall || !after || *after < *before)
        return 10;
    auto impossible = services::elapsed(steady_clock::time_point::min(), steady_clock::time_point::max());
    if (impossible || impossible.error().message != "observation duration is out of range")
        return 11;
    return 0;
}
} // namespace

int main() { return check(); }
