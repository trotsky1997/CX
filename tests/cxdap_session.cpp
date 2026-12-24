// SPDX-License-Identifier: Apache-2.0
// Source-only units: fake engine, ordinary launch-path fixture, no program run.
#include "cxdbg_test_engine.hpp"
#include <iostream>

namespace {
using namespace cx;
using namespace cx::debug;
using namespace cx::debug::test;
struct Harness {
    EngineFixture* engine;
    DapSession session;
    explicit Harness(const Path& root, bool all = false)
        : Harness(std::make_unique<EngineFixture>(), root, all) {}
private:
    Harness(std::unique_ptr<EngineFixture> fixture, const Path& root, bool all)
        : engine(fixture.get()), session(std::move(fixture), root) { engine->all_threads = all; }
};
void lifecycle(const Path& fixtures) {
    Harness test(fixtures);
    require(response(test.session.handle(request(1, "threads")))["success"] == false, "initialize precedes operations");
    const auto initialized = test.session.handle(request(2, "initialize"));
    require(initialized.size() == 2 && response(initialized)["success"] == true, "initialize response and actual protocol initialized event");
    event(initialized, "initialized");
    const auto& capabilities = response(initialized)["body"];
    require(capabilities["supportsReadMemoryRequest"] == false && capabilities["cxdbg"]["attach"] == false &&
        capabilities["cxdbg"]["sourceStepping"] == false && capabilities["supportsSteppingGranularity"] == true,
        "capabilities state actual supported granularity and unavailable operations");
    const auto launch = test.session.handle(request(3, "launch", {
        {"program", "program.cpp"}, {"cwd", "."}, {"stopOnEntry", true},
        {"args", Json::array({"two words", "\xE4\xB8\xAD\xE6\x96\x87"})}, {"env", {{"CXDBG_CASE", "explicit"}}}
    }));
    require(launch.empty() && test.engine->launches == 0, "launch response waits for the actual configurationDone startup");
    const auto configured = test.session.handle(request(4, "configurationDone"));
    require(response(configured)["success"] == true && test.engine->launches == 1, "configurationDone reaches engine");
    require(test.engine->launched.arguments.size() == 2 && test.engine->launched.environment[0].first == "CXDBG_CASE", "argv and environment reach same launch");
    require(event(configured, "process")["body"]["systemProcessId"] == 42 &&
        event(configured, "thread")["body"]["threadId"] == 7 && event(configured, "stopped")["body"]["threadId"] == 7,
        "engine process/thread identities are used without invented thread one");
    require(event(configured, "stopped")["body"]["allThreadsStopped"] == false, "partial thread control is not called an all-thread stop");
    const auto threads = test.session.handle(request(5, "threads"));
    require(response(threads)["body"]["threads"][0]["id"] == 7, "threads consume actual engine list");
    require(response(test.session.handle(request(6, "continue", {{"threadId", 99}})))["success"] == false && test.engine->resumes == 0,
        "another thread identity never reaches engine");
    const auto continued = test.session.handle(request(7, "continue", {{"threadId", 7}}));
    require(response(continued)["success"] == true && test.engine->resumes == 1 &&
        event(continued, "continued")["body"]["allThreadsContinued"] == false, "continue uses controlled thread scope");
    const auto paused = test.session.handle(request(8, "pause", {{"threadId", 7}}));
    require(response(paused)["success"] == true && test.engine->pauses == 1 &&
        event(paused, "stopped")["body"]["reason"] == "pause", "pause consumes reported stop event");
    require(response(test.session.handle(request(9, "stepIn", {{"threadId", 7}})))["success"] == false && test.engine->steps == 0,
        "source-default step is not mapped to machine instruction");
    const auto instruction = test.session.handle(request(10, "stepIn", {{"threadId", 7}, {"granularity", "instruction"}}));
    require(response(instruction)["success"] == true && test.engine->steps == 1, "explicit instruction step reaches engine");
    require(event(test.session.poll(std::chrono::milliseconds(0)), "stopped")["body"]["reason"] == "step", "step completion comes from engine poll");
    require(response(test.session.handle(request(11, "next", {{"threadId", 7}, {"granularity", "instruction"}})))["success"] == false,
        "step-over is not invented from instruction step-in");
    const auto terminated = test.session.handle(request(12, "terminate"));
    require(response(terminated)["success"] == true && test.engine->terminations == 1 && test.session.finished(), "terminate progresses owned exit");
    event(terminated, "exited"); event(terminated, "terminated");
    const auto disconnected = test.session.handle(request(13, "disconnect"));
    require(response(disconnected)["success"] == true && test.engine->terminations == 1 && test.session.poll(std::chrono::milliseconds(0)).empty(),
        "disconnect after exit is idempotent");
}
void unavailable_requests(const Path& fixtures) {
    Harness test(fixtures, true);
    test.session.handle(request(1, "initialize"));
    for (const auto& command : {"attach", "readMemory", "writeMemory", "disassemble", "stackTrace", "variables", "evaluate"})
        require(response(test.session.handle(request(2, command, {{"processId", 9999}, {"memoryReference", "arbitrary"}})))["success"] == false,
            "unavailable inspection or attach request refused");
    require(test.engine->launches == 0 && test.engine->resumes == 0 && test.engine->terminations == 0,
        "unavailable requests produce no engine actions");
    const auto breakpoints = test.session.handle(request(3, "setBreakpoints", {
        {"source", {{"path", "program.cpp"}}}, {"breakpoints", Json::array({{{"line", 1}}, {{"line", 2}}})}
    }));
    require(response(breakpoints)["success"] == true && response(breakpoints)["body"]["breakpoints"].size() == 2 &&
        response(breakpoints)["body"]["breakpoints"][0]["verified"] == false, "each requested breakpoint is explicitly unverified");
    require(response(test.session.handle(request(4, "setExceptionBreakpoints", {{"filters", Json::array()}})))["success"] == true,
        "empty exception configuration can finish client setup");
    const auto closed = test.session.handle(request(5, "disconnect"));
    require(response(closed)["success"] == true && test.session.finished() && test.engine->terminations == 0,
        "disconnect before launch cancels session without an invented exit");
}
void launch_arguments(const Path& fixtures) {
    Harness test(fixtures);
    test.session.handle(request(1, "initialize"));
    require(response(test.session.handle(request(2, "configurationDone")))["success"] == false, "missing launch does not configure engine");
    require(response(test.session.handle(request(3, "launch", {{"program", "../program.cpp"}})))["success"] == false,
        "program outside selected root rejected");
    require(response(test.session.handle(request(4, "launch", {{"program", "program.cpp"}, {"args", Json::array({1})}})))["success"] == false,
        "argv type rejected");
    require(response(test.session.handle(request(5, "launch", {{"program", "program.cpp"}, {"env", {{"BAD=NAME", "x"}}}})))["success"] == false,
        "environment entry rejected before launch");
    require(response(test.session.handle(request(6, "launch", {{"program", "program.cpp"}, {"args", Json::array({string("a\0b", 3)})}})))["success"] == false,
        "NUL argument rejected before native path");
    require(test.engine->launches == 0, "invalid local launch never starts a child");
    require(test.session.handle(request(7, "launch", {{"program", "program.cpp"}, {"stopOnEntry", false}})).empty(),
        "valid later launch remains pending until actual startup");
    const auto configured = test.session.handle(request(8, "configurationDone"));
    require(response(configured)["success"] == true && test.engine->launched.stop_on_entry == false,
        "early configuration error does not poison real configurationDone");
    require(event(configured, "continued")["body"]["threadId"] == 7, "run without entry uses actual engine event");
}
void malformed_messages(const Path& fixtures) {
    Harness test(fixtures);
    const auto type = test.session.handle({{"seq", 9}, {"type", false}, {"command", Json::object()}});
    require(response(type)["success"] == false && response(type)["request_seq"] == 9, "malformed field types retain safe response identity");
    const auto lsp = test.session.handle({{"jsonrpc", "2.0"}, {"id", 1}, {"method", "initialize"}});
    require(response(lsp)["success"] == false && response(lsp)["request_seq"] == 0, "LSP envelopes are not accepted as DAP");
    test.session.handle(request(10, "initialize"));
    require(response(test.session.handle(request(11, "initialize")))["success"] == false, "duplicate initialize refused");
}
void default_debug_configuration(const Path& fixtures) {
    editor::Session session; session.root = fixtures;
    const auto own = editor::debug_configuration(session, {{"program", "program.cpp"}, {"pdb", "program.pdb"},
        {"sourceMap", {{"/generated", "/original"}}}});
    require(own["backend"] == "cxdap" && own["adapter"]["program"] == "cx" && own["adapter"]["args"][0] == "dap" &&
        own["adapter"]["engine"] == "cxdbg", "configuration default routes to actual own adapter and engine");
    require(!own["requestArguments"].contains("pdb") && own["requestArguments"].contains("symbolFile") &&
        own["requestArguments"].contains("sourceMap") && own["sourceMapping"]["consumedByEngine"] == false &&
        own["sourceMapping"]["prefixMapsConsumedByAdapter"]==true && own["sourceMapping"]["cpp2MapsConsumedByAdapter"]==false &&
        own["capabilities"]["offlineDebugMaterials"]["sourceBreakpoints"] == false,
        "explicit PDB and prefix rules reach the owned adapter while engine breakpoints remain unavailable");
    const auto compatibility = editor::debug_configuration(session, {{"backend", "gdb"}, {"program", "program.cpp"}});
    require(compatibility["adapter"]["program"] == "gdb" && compatibility["capabilities"]["delegatedToAdapter"] == true,
        "explicit compatibility backend remains available");
    bool attach = false;
    try { editor::debug_configuration(session, {{"request", "attach"}, {"processId", 42}}); }
    catch (const std::exception&) { attach = true; }
    require(attach, "own default configuration cannot request attach");
}
}
int main(int argc, char** argv) {
    try {
        const auto fixtures = argc == 2 ? cx::fs::absolute(cx::path(argv[1]))
            : cx::fs::absolute(cx::path(__FILE__)).parent_path() / "fixtures/cxdap";
        lifecycle(fixtures); unavailable_requests(fixtures); launch_arguments(fixtures); malformed_messages(fixtures); default_debug_configuration(fixtures);
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}

