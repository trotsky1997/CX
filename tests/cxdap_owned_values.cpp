// SPDX-License-Identifier: Apache-2.0
// The fixture engine supplies events and frames; no child process is executed.
#include "cxdbg_material_fixture.hpp"
#include "cxdbg_test_engine.hpp"
#include "../src/editor_dap_value_views.hpp"
#include <cassert>
using namespace cx;
using namespace cx::debug;
using namespace cx::debug::test;
int main() {
    fixture::Directory files;
    const auto program = files.write("owned.exe", fixture::pe());
    auto engine = std::make_unique<EngineFixture>();
    auto* owned = engine.get(); owned->stack = true;
    owned->stack_value.available = true;
    owned->stack_value.frames = {{0x1000, 0x7000, 0x7020}, {0x2000, 0x7030, 0}};
    unsigned calls = 0;
    DapSession session(std::move(engine), files.root, [&](const OwnedValueFrame& frame) {
        ++calls;
        assert(owned->state() == State::stopped && frame.process == owned->process_id() && frame.thread == 7 && frame.stop_epoch > 0 && frame.frame_id > 0);
        if (frame.native.pc != 0x1000) return OwnedValueSnapshot{false, {}, "no source locals for this frame"};
        using Value = editor::DapLocalValue;
        return OwnedValueSnapshot{true, {
            {"answer", Value::scalar("42", "int")},
            {"items", Value::array({Value::text("one"), Value::text("two")})},
            {"result", Value::result(true, Value::object({{"code", Value::scalar("7", "int")}}))},
            {"optimized", Value::optimized("not present in this stop")},
            {"missing", Value::unavailable("not supplied")}}, {}};
    });
    const auto init = session.handle(request(1, "initialize"));
    assert(response(init).at("body").at("cxdbg").at("stackVariables") == true);
    assert(response(session.handle(request(2, "scopes", {{"frameId", 1}}))).at("success") == false && calls == 0);
    session.handle(request(3, "launch", {{"program", u8(program)}, {"stopOnEntry", true}}));
    assert(response(session.handle(request(4, "configurationDone"))).at("success") == true);
    const auto stack = session.handle(request(5, "stackTrace", {{"threadId", 7}, {"levels", 2}}));
    const auto first = response(stack).at("body").at("stackFrames").at(0).at("id");
    const auto second = response(stack).at("body").at("stackFrames").at(1).at("id");
    const auto scopes = session.handle(request(6, "scopes", {{"frameId", first}}));
    assert(response(scopes).at("success") == true && calls == 1);
    const auto reference = response(scopes).at("body").at("scopes").at(0).at("variablesReference");
    session.handle(request(7, "scopes", {{"frameId", first}}));
    assert(calls == 1);
    const auto locals = session.handle(request(8, "variables", {{"variablesReference", reference}, {"filter", "named"}}));
    const auto& values = response(locals).at("body").at("variables");
    assert(values.size() == 5 && values.at(0).at("value") == "42" && values.at(1).at("indexedVariables") == 2);
    const auto items = values.at(1).at("variablesReference");
    const auto page = session.handle(request(9, "variables", {{"variablesReference", items}, {"filter", "indexed"}, {"start", 1}, {"count", 1}}));
    assert(response(page).at("body").at("variables").size() == 1 && response(page).at("body").at("variables").at(0).at("name") == "1");
    assert(response(session.handle(request(10, "scopes", {{"frameId", second}}))).at("success") == false && calls == 2);
    session.handle(request(11, "scopes", {{"frameId", second}}));
    assert(calls == 2); // An unavailable snapshot is also memoized for this stop.
    assert(response(session.handle(request(12, "scopes", {{"frameId", 99999}}))).at("success") == false && calls == 2);
    session.handle(request(13, "continue", {{"threadId", 7}}));
    assert(response(session.handle(request(14, "variables", {{"variablesReference", reference}}))).at("success") == false);
    session.handle(request(15, "pause", {{"threadId", 7}}));
    assert(response(session.handle(request(16, "scopes", {{"frameId", first}}))).at("success") == false);
    assert(response(session.handle(request(17, "variables", {{"variablesReference", reference}}))).at("success") == false);
    const auto new_stack = session.handle(request(18, "stackTrace", {{"threadId", 7}, {"levels", 1}}));
    const auto new_frame = response(new_stack).at("body").at("stackFrames").at(0).at("id");
    assert(new_frame != first);
    const auto new_scope = session.handle(request(19, "scopes", {{"frameId", new_frame}}));
    assert(response(new_scope).at("success") == true && calls == 3);
    assert(response(new_scope).at("body").at("scopes").at(0).at("variablesReference") != reference);
    session.handle(request(20, "terminate"));
    assert(response(session.handle(request(21, "variables", {{"variablesReference", items}}))).at("success") == false);
    DapSession builtin(std::make_unique<EngineFixture>(), files.root);
    assert(response(builtin.handle(request(1, "initialize"))).at("body").at("cxdbg").at("stackVariables") == false);
}
