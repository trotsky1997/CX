// SPDX-License-Identifier: Apache-2.0
#include "native_api_worker_launch.hpp"
#include "worker_deadline.hpp"
#include <cx/api/worker_ipc_control.hpp>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string_view>

namespace {
using namespace std::chrono;
using namespace cx::api;
struct Clock {
    steady_clock::time_point tick;
    bool unavailable = false;
    unsigned reads = 0;
    cx::services::MonotonicReading monotonic_now() {
        ++reads;
        if (unavailable)
            return std::unexpected(cx::services::ClockError{"controlled read failed"});
        return tick;
    }
};

bool boundary() {
    const auto start = steady_clock::time_point(seconds(10));
    Clock clock{start};
    auto unlimited = worker_deadline_reached(clock, start, milliseconds(0));
    if (!unlimited || *unlimited || clock.reads != 0)
        return false;
    for (int offset : {999, 1000, 1001}) {
        clock.tick = start + microseconds(offset);
        auto expired = worker_deadline_reached(clock, start, milliseconds(1));
        if (!expired || *expired != (offset >= 1000))
            return false;
    }
    clock.tick = start - milliseconds(1);
    if (worker_deadline_reached(clock, start, milliseconds(1)))
        return false;
    clock.unavailable = true;
    auto failed = worker_deadline_reached(clock, start, milliseconds(1));
    return !failed && failed.error().message == "controlled read failed";
}

int child() {
    const char *prefix = std::getenv(worker_control_prefix_environment);
    if (!prefix)
        return 21;
    auto peer = WorkerControlPeer::open(prefix, 0);
    if (!peer || !peer->mark_ready())
        return 22;
    auto stop = peer->wait_for_stop(seconds(12));
    if (!stop || !*stop)
        return 23;
    std::cout << "received-stop\n";
    return 0;
}
} // namespace

int main(int argc, char **argv) {
    if (argc >= 2 && std::string_view(argv[1]) == "--child")
        return child();
    if (argc != 2 || !boundary())
        return 1;
    WorkerProgram program;
    program.executable = std::filesystem::absolute(argv[0]).string();
    program.arguments = {"--child"};
    RunnerRequest request;
    request.options.endpoint = *runner_endpoint("127.0.0.1", "0");
    request.options.workers = 1;
    request.options.max_connections = 1;
    WorkerPlanOptions options;
    options.process_count = 1;
    options.shutdown_budget = seconds(4);
    auto plan = make_worker_plan(request, program, options);
    if (!plan)
        return 2;
    auto result = launch_native_worker_group(*plan, argv[1], seconds(8), seconds(2));
    if (!result) {
        std::cerr << result.error() << "\n";
        return 3;
    }
    const auto &report = result->report;
    std::cout << report.dump() << "\n";
    if (result->status != 124 || report.at("deadlineReached") != true ||
        report.at("startupTimedOut") != false || report.at("stopRequested") != true ||
        report.at("forced") != false || report.at("ready").size() != 1 ||
        report.at("processes").size() != 1 || report.at("processes").at(0).at("status") != 0 ||
        result->out.find("received-stop") == std::string::npos)
        return 4;
    return 0;
}
