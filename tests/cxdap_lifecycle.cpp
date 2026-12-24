// SPDX-License-Identifier: Apache-2.0
#include "cxdbg_test_engine.hpp"
#include "../src/cxdbg_terminal.hpp"
#include <sstream>
#include <iostream>
using namespace cx;
using namespace cx::debug;
using namespace cx::debug::test;
namespace {
const Json& reply(const std::vector<Json>& messages, std::int64_t id) {
    for (const auto& message : messages) if (message.value("type", string{}) == "response" && message.at("request_seq") == id) return message;
    throw std::runtime_error("matching deferred response not found");
}
struct SessionFixture {
    EngineFixture* controlled;
    DapSession session;
    SessionFixture(const Path& root, bool native = true) : SessionFixture(root, std::make_unique<EngineFixture>(), native) {}
    SessionFixture(const Path& root, std::unique_ptr<EngineFixture> engine, bool native)
        : controlled(engine.get()), session(std::move(engine), root) {
        controlled->module_support = controlled->exception_support = native;
    }
};
void module_exception_lifecycle(const Path& root) {
    SessionFixture test(root);
    const auto initialized = test.session.handle(request(1, "initialize"));
    const auto& caps = reply(initialized, 1).at("body");
    require(caps.at("supportsModulesRequest") == true && caps.at("supportsExceptionInfoRequest") == true && caps.at("supportsCancelRequest") == true, "capabilities follow actual engine interfaces");
    require(test.session.handle(request(2, "launch", {{"program", "program.cpp"}})).empty() && test.controlled->launches == 0, "launch is outstanding before actual native startup");
    const auto started = test.session.handle(request(3, "configurationDone"));
    require(reply(started, 2).at("success") == true && reply(started, 3).at("success") == true && test.controlled->launches == 1, "actual engine startup completes both original launch and configuration requests");
    require(event(started, "module").at("body").at("reason") == "new", "actual module event enters the ordinary DAP stream");
    const auto listed = reply(test.session.handle(request(4, "modules", {{"startModule", 0}, {"moduleCount", 1}})), 4).at("body");
    require(listed.at("totalModules") == 1 && listed.at("modules").size() == 1 && listed.at("modules")[0].at("path") == u8(root / "program.cpp"), "modules reports only the explicit owned main image");
    require(listed.at("modules")[0].at("cxdbg").at("runtimeImageBaseKnown") == false && !listed.at("modules")[0].contains("addressRange"), "missing runtime mapping remains unknown");
    require(reply(test.session.handle(request(5, "modules", {{"startModule", 1}})), 5).at("body").at("modules").empty(), "module paging does not invent more images");
    require(reply(test.session.handle(request(6, "exceptionInfo", {{"threadId", 7}})), 6).at("success") == false, "an entry stop is not a native exception");
    test.controlled->native_exception = ExceptionStop{7, "signal:11", "Fixture signal-delivery stop", "always", "posix-signal", 11, std::nullopt};
    test.controlled->pending.push_back({{EventKind::stopped, 42, 7, 11, "exception", "Fixture signal-delivery stop"}});
    require(event(test.session.poll(std::chrono::milliseconds(0)), "stopped").at("body").at("reason") == "exception", "exception reason comes from the engine stop event");
    const auto info = reply(test.session.handle(request(7, "exceptionInfo", {{"threadId", 7}})), 7).at("body");
    require(info.at("exceptionId") == "signal:11" && info.at("breakMode") == "always" && info.at("cxdbg").at("code") == 11, "exceptionInfo exposes the actual native stop identity and code");
    const auto queries = test.controlled->exception_requests;
    require(reply(test.session.handle(request(8, "exceptionInfo", {{"threadId", 999}})), 8).at("success") == false && test.controlled->exception_requests == queries, "foreign thread identity never reaches native exception query");
    test.session.handle(request(9, "continue", {{"threadId", 7}}));
    require(reply(test.session.handle(request(10, "exceptionInfo", {{"threadId", 7}})), 10).at("success") == false, "resume invalidates the previous exception stop");
    const auto completed_cancel = test.session.handle(request(11, "cancel", {{"requestId", 2}}));
    require(reply(completed_cancel, 11).at("success") == true && reply(completed_cancel, 11).at("body").at("cxdbg").at("cancelledPendingLaunch") == false && test.controlled->terminations == 0, "cancelling a completed request never terminates the owned child");
    const auto stopped = test.session.handle(request(12, "terminate"));
    require(reply(stopped, 12).at("success") == true && event(stopped, "module").at("body").at("reason") == "removed" && test.session.finished(), "owned exit emits module removal and actual session termination");
}
void pending_and_failed_launch(const Path& root) {
    SessionFixture test(root, false); test.session.handle(request(1, "initialize"));
    require(test.session.handle(request(2, "launch", {{"program", "program.cpp"}})).empty(), "valid launch is pending");
    const auto cancelled = test.session.handle(request(3, "cancel", {{"requestId", 2}}));
    require(reply(cancelled, 2).at("success") == false && reply(cancelled, 2).at("message") == "cancelled" && reply(cancelled, 3).at("success") == true && test.controlled->launches == 0, "cancel completes the original pending launch without creating a process");
    require(reply(test.session.handle(request(4, "configurationDone")), 4).at("success") == false && test.controlled->launches == 0, "cancelled launch cannot start at a later configurationDone");
    test.controlled->launch_failure = true;
    test.session.handle(request(5, "launch", {{"program", "program.cpp"}}));
    const auto failed = test.session.handle(request(6, "configurationDone"));
    require(reply(failed, 5).at("success") == false && reply(failed, 6).at("success") == false && reply(failed, 5).at("message") == "fixture startup failed", "native startup error fails both original and configuration replies");
    test.controlled->launch_failure = false;
    test.session.handle(request(7, "launch", {{"program", "program.cpp"}}));
    const auto retried = test.session.handle(request(8, "configurationDone"));
    require(reply(retried, 7).at("success") == true && reply(retried, 8).at("success") == true, "an idle engine can retry after a real startup error");
    SessionFixture abandoned(root); abandoned.session.handle(request(1, "initialize"));
    abandoned.session.handle(request(2, "launch", {{"program", "program.cpp"}}));
    const auto closed = abandoned.session.handle(request(3, "disconnect"));
    require(reply(closed, 2).at("message") == "cancelled" && reply(closed, 3).at("success") == true && abandoned.session.finished() && abandoned.controlled->launches == 0 && abandoned.controlled->terminations == 0, "disconnect settles pending launch without a fake process exit");
    for (const auto& message : closed) require(message.value("event", string{}) != "exited", "a never-started launch has no OS exit event");
}
void terminal_queries(const Path& root) {
    EngineFixture engine; engine.module_support = engine.exception_support = true;
    LaunchOptions options; options.program = root / "program.cpp"; options.directory = root;
    InputFixture input;
    input.chunks.push_back({InputState::data, "modules\nexception\nquit\n", [&] {
        engine.native_exception = ExceptionStop{7, "signal:11", "Fixture native stop", "always", "posix-signal", 11, std::nullopt};
    }});
    std::ostringstream program, status;
    require(debug_terminal(engine, options, input, program, status) == 0 && engine.terminations == 1, "terminal module and exception commands use the same owned engine");
    require(status.str().find("program.cpp") != string::npos && status.str().find("signal:11") != string::npos && program.str().empty(), "debugger metadata stays out of child stdout");
}
}
int main() {
    try {
        Temp arena; const auto root = fs::canonical(arena.dir);
        write(root / "program.cpp", "// fake engine launch input; never executed\n");
        module_exception_lifecycle(root); pending_and_failed_launch(root); terminal_queries(root);
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
