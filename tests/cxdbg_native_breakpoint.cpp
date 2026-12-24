// SPDX-License-Identifier: Apache-2.0
// Native instruction breakpoint test for an explicitly owned cxdbg child.
#include "../src/cxdbg.hpp"
#include "../src/cxdbg_pe_exports.hpp"

#include <chrono>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace cx::debug;

void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

void operation(bool value, const std::string& error) {
    if (!value) throw std::runtime_error(error.empty() ? "debugger operation failed" : error);
}

Event wait_for(Engine& engine, EventKind kind, std::chrono::steady_clock::time_point deadline, const char* phase) {
    while (std::chrono::steady_clock::now() < deadline) {
        std::string error;
        const auto events = engine.poll(std::chrono::milliseconds(20), error);
        if (!error.empty()) throw std::runtime_error(error);
        for (const auto& event : events) {
            if (event.kind == EventKind::exited && kind != EventKind::exited)
                throw std::runtime_error(std::string(phase) + ": owned child exited with " + std::to_string(event.exit_code));
            if (event.kind == kind) return event;
        }
    }
    throw std::runtime_error(std::string(phase) + ": expected owned debug event did not arrive");
}

std::string read_fixture(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("could not open the explicit breakpoint fixture PE");
    return std::string(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
}

std::uint64_t find_site_rva(const std::filesystem::path& program) {
    const auto bytes = read_fixture(program);
    const auto parsed = parse_pe_exports(bytes);
    if (!parsed) throw std::runtime_error("could not parse breakpoint fixture exports: " + parsed.error);

    for (const auto& entry : parsed.info->exports) {
        for (const auto& name : entry.names) {
            if (name == "owned_breakpoint_site") {
                if (entry.forwarder) throw std::runtime_error("breakpoint fixture export unexpectedly forwards");
                return entry.rva;
            }
        }
    }
    throw std::runtime_error("breakpoint fixture does not export owned_breakpoint_site");
}

int run_breakpoint(const std::filesystem::path& program) {
    auto engine = make_local_engine();
    if (!engine || !engine->supports_instruction_breakpoints()) return 77;

    const auto rva = find_site_rva(program);
    LaunchOptions options;
    options.program = program;
    options.directory = program.parent_path();
    options.stop_on_entry = true;

    std::string error;
    operation(engine->launch(options, error), error);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);

    const auto entry = wait_for(*engine, EventKind::stopped, deadline, "entry");
    require(entry.thread != 0, "entry stop must identify the owned child thread");
    require(entry.reason == "entry", "child must initially stop on entry");

    error.clear();
    operation(engine->set_main_image_breakpoints({rva}, error), error);
    error.clear();
    operation(engine->resume(entry.thread, error), error);

    const auto first = wait_for(*engine, EventKind::stopped, deadline, "first breakpoint");
    require(first.thread != 0, "first breakpoint stop must identify its thread");
    require(first.reason == "breakpoint", "first instruction breakpoint must report a breakpoint stop");

    error.clear();
    operation(engine->resume(first.thread, error), error);
    const auto second = wait_for(*engine, EventKind::stopped, deadline, "second breakpoint");
    require(second.thread != 0, "second breakpoint stop must identify its thread");
    require(second.reason == "breakpoint", "second instruction breakpoint must report a breakpoint stop");

    error.clear();
    operation(engine->set_main_image_breakpoints({}, error), error);
    error.clear();
    operation(engine->resume(second.thread, error), error);
    const auto exited = wait_for(*engine, EventKind::exited, deadline, "exit after clearing");
    require(exited.kind == EventKind::exited, "cleared breakpoint child must produce an exit event");
    require(engine->state() == State::exited, "owned child must reach exited state");
    require(exited.exit_code == 0, "breakpoint fixture must exit successfully");
    return 0;
}
}

int main(int argc, char** argv) {
#if !defined(_WIN32) || (!defined(_M_X64) && !defined(__x86_64__))
    (void)argc;
    (void)argv;
    return 77;
#else
    if (argc != 2) {
        std::cerr << "usage: cxdbg-native-breakpoint EXPLICIT_CXDBG_BREAKPOINT_CHILD\n";
        return 2;
    }
    try {
        const auto program = std::filesystem::absolute(std::filesystem::path(argv[1])).lexically_normal();
        return run_breakpoint(program);
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
#endif
}
