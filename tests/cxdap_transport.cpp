// SPDX-License-Identifier: Apache-2.0
#include "cxdbg_test_engine.hpp"
#include "../src/cxdbg_output.hpp"
#include "../src/cxdbg_terminal.hpp"
#include <iostream>
#include <sstream>

namespace {
using namespace cx;
using namespace cx::debug;
using namespace cx::debug::test;
string framed(const Json& message) {
    std::ostringstream output; editor::write_message(output, message); return output.str();
}
void output_text() {
    OutputText text;
    require(text.append("A\xF0") == "A", "incomplete UTF-8 held");
    require(text.append("\x9F\x98").empty(), "multiple split reads held");
    require(text.append("\x80Z") == "\xF0\x9F\x98\x80Z", "split code point restored");
    require(text.append("\xE2\x82").empty() && text.append({}, true) == "\xEF\xBF\xBD", "truncated output finalized once");
    const auto malformed = text.append("\xED\xA0\x80\xFF");
    require(!malformed.empty() && Json{{"output", malformed}}.dump().find("output") != string::npos, "invalid output remains representable as JSON text");
    const auto zero = text.append(std::string_view("A\0B", 3));
    require(zero.size() == 3 && Json{{"output", zero}}.dump().find("\\u0000") != string::npos, "NUL stays inside JSON payload");
}
void fragmented_frames() {
    const auto first = framed(request(1, "initialize"));
    const auto second = framed(request(2, "threads"));
    DapFrames frames;
    require(frames.feed(first.substr(0, 7)).empty(), "fragmented header waits");
    require(frames.feed(first.substr(7, first.size() - 8)).empty(), "fragmented payload waits");
    const auto ready = frames.feed(first.substr(first.size() - 1) + second);
    require(ready.size() == 2 && ready[0]["command"] == "initialize" && ready[1]["command"] == "threads", "coalesced frames are parsed separately");
    frames.finish();
    bool duplicate = false;
    try { DapFrames{}.feed("Content-Length: 2\r\nContent-Length: 2\r\n\r\n{}"); }
    catch (const std::exception&) { duplicate = true; }
    require(duplicate, "duplicate length rejected");
    bool incomplete = false;
    try { DapFrames partial; partial.feed(first.substr(0, first.size() - 1)); partial.finish(); }
    catch (const std::exception&) { incomplete = true; }
    require(incomplete, "partial EOF is not a successful close");
    bool excessive = false;
    try { DapFrames tiny({128, 16}); tiny.feed("Content-Length: 17\r\n\r\n"); }
    catch (const std::exception&) { excessive = true; }
    require(excessive, "message byte cap enforced before waiting for body");
}
void idle_input_events(const Path& fixtures) {
    auto fixture = std::make_unique<EngineFixture>();
    auto* engine = fixture.get();
    DapSession session(std::move(fixture), fixtures);
    InputFixture input;
    const auto initialize = framed(request(1, "initialize"));
    input.chunks.push_back({InputState::data, initialize.substr(0, 11), {}});
    input.chunks.push_back({InputState::data, initialize.substr(11), {}});
    input.chunks.push_back({InputState::data, framed(request(2, "launch", {{"program", "program.cpp"}, {"stopOnEntry", false}})) + framed(request(3, "configurationDone")), {}});
    input.chunks.push_back({InputState::idle, {}, [engine] {
        engine->pending.push_back({{EventKind::output, 42, 7, 0, "stdout", "Content-Length: 999\r\n\r\nchild text\n"},
            {EventKind::output, 42, 7, 0, "stderr", "child error \xF0\x9F\x98\x80\n"},
            {EventKind::thread_exited, 42, 7, 0, "exited", {}}, {EventKind::exited, 42, 7, 9, "exited", {}}});
    }});
    std::stringstream output;
    require(serve_dap(session, input, output) == 0 && session.finished(), "program events progress while input is idle");
    bool stdout_event = false, stderr_event = false, exited = false;
    std::int64_t previous = 0;
    while (const auto message = editor::read_message(output)) {
        require((*message)["seq"].get<std::int64_t>() > previous && !message->contains("jsonrpc"), "DAP envelope and sequence remain separate from LSP");
        previous = (*message)["seq"].get<std::int64_t>();
        if (message->value("event", string{}) == "output") {
            if ((*message)["body"]["category"] == "stdout") stdout_event = true;
            if ((*message)["body"]["category"] == "stderr") stderr_event = true;
        }
        if (message->value("event", string{}) == "exited") { exited = true; require((*message)["body"]["exitCode"] == 9, "actual fixture exit code"); }
    }
    require(stdout_event && stderr_event && exited, "child text appears only in classified DAP output frames");
}
void terminal_controls() {
    EngineFixture engine;
    InputFixture input;
    input.chunks.push_back({InputState::data, "threads\nc\n", {}});
    input.chunks.push_back({InputState::idle, {}, [&engine] {
        engine.pending.push_back({{EventKind::output, 42, 7, 0, "stdout", "program stdout\n"},
            {EventKind::output, 42, 7, 0, "stderr", "program stderr\n"},
            {EventKind::exited, 42, 7, 5, "exited", {}}});
    }});
    LaunchOptions options; options.program = "explicit-fixture";
    std::ostringstream program, debugger;
    require(debug_terminal(engine, options, input, program, debugger) == 5, "terminal returns owned program exit");
    require(engine.resumes == 1 && engine.launches == 1, "terminal commands reach same engine");
    require(program.str() == "program stdout\n" && debugger.str().find("program stderr") != string::npos && debugger.str().find("7  main") != string::npos,
        "terminal program output is separate from debugger status");
    EngineFixture cancelled;
    InputFixture closed;
    std::ostringstream unused, status;
    require(debug_terminal(cancelled, options, closed, unused, status) == 0 && cancelled.terminations == 1,
        "closing control input terminates only its owned stopped fixture");
}
}
int main(int argc, char** argv) {
    try {
        const auto fixtures = argc == 2 ? cx::fs::absolute(cx::path(argv[1]))
            : cx::fs::absolute(cx::path(__FILE__)).parent_path() / "fixtures/cxdap";
        output_text(); fragmented_frames(); idle_input_events(fixtures); terminal_controls();
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
