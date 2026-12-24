#include <cx/gpui/debug_view.hpp>

#include <cassert>
#include <string>

using namespace cx::gpui::debug_view;

int main() {
    Model model;
    assert(!model.request_continue());
    assert(!model.request_pause());
    assert(!model.request_terminate());
    assert(model.request_launch("demo"));

    model.select_local_session(7, false);
    assert(!model.request_continue());
    model.select_local_session(7, true);
    model.set_state(SessionState::stopped);
    model.set_threads({{11, "worker", true}});
    model.set_frame({"work", "sample.cpp", 9});
    model.append_output("hello");
    assert(model.request_continue());
    assert(model.request_pause());
    assert(model.request_terminate());
    assert(model.threads().size() == 1 && model.threads()[0].id == 11);
    assert(model.frame().line == 9);
    assert(model.output().size() == 1 && model.output()[0] == "hello");

    ActionRequest action;
    assert(model.pop_action(action) && action.kind == ActionKind::launch && action.session_id == 0);
    assert(model.pop_action(action) && action.kind == ActionKind::continue_session && action.session_id == 7);
    model.clear_selection();
    assert(!model.request_pause());
    assert(model.pop_action(action) && action.kind == ActionKind::pause);
    assert(model.pop_action(action) && action.kind == ActionKind::terminate);
    assert(!model.pop_action(action));
}
