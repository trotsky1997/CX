#include "cxdbg_gpui_test_engine.hpp"
#include "../src/cxdbg_gpui_workbench.hpp"

#include <cassert>

using namespace cx::debug;
using namespace cx::debug::gpui_session;
using namespace cx::debug::gpui_workbench;
using namespace cx::gpui;
using cx::debug::State;
using cxdbg_gpui_fixture::Probe;
namespace fixture=cxdbg_gpui_fixture;
namespace {
class StepEngine final : public Engine {
public:
    explicit StepEngine(std::shared_ptr<Probe> probe):probe_(probe),engine_(std::move(probe)) {}
    bool supported=true, step_fails=false;
    unsigned steps=0;
    std::uint64_t stepped_thread=0;
    bool launch(const LaunchOptions& options,std::string& error) override { return engine_.launch(options,error); }
    bool resume(std::uint64_t thread,std::string& error) override { return engine_.resume(thread,error); }
    bool pause(std::string& error) override { return engine_.pause(error); }
    bool step(std::uint64_t thread,std::string& error) override {
        ++steps; stepped_thread=thread;
        if(step_fails) { error="Step failed"; return false; }
        assert(probe_->state==State::stopped && thread==77);
        probe_->state=State::running; return true;
    }
    bool terminate(std::string& error) override { return engine_.terminate(error); }
    std::vector<Event> poll(std::chrono::milliseconds wait,std::string& error) override { return engine_.poll(wait,error); }
    State state() const noexcept override { return engine_.state(); }
    std::vector<Thread> threads() const override { return engine_.threads(); }
    std::uint64_t process_id() const noexcept override { return engine_.process_id(); }
    bool supports_step() const noexcept override { return supported; }
private:
    std::shared_ptr<Probe> probe_;
    fixture::FixtureEngine engine_;
};
void workbench_steps_an_owned_stopped_thread() {
    auto probe=std::make_shared<Probe>();
    StepEngine* engine=nullptr;
    auto session=std::make_shared<LocalDebugSession>([&] {
        auto result=std::make_unique<StepEngine>(probe);
        engine=result.get();
        return result;
    });
    assert(session->configure(fixture::options()));
    auto state=WorkbenchState::create(DebugMaterials{},"step");
    std::string error;
    assert(state->set_debug_session(session,error));
    assert(!state->apply_action(Action::of(StepDebugSession{})));
    assert(state->apply_action(Action::of(StartDebugSession{})));
    probe->batches.push_back({{fixture::stopped()},State::stopped,{}});
    assert(state->poll_debug_session());
    assert(state->apply_action(Action::of(StepDebugSession{})));
    assert(engine->steps==1 && engine->stepped_thread==77 && !session->can_step());
    assert(!state->apply_action(Action::of(StepDebugSession{})));
}
void step_requires_supported_stopped_owned_thread() {
    LocalDebugSession absent;
    assert(!absent.can_step() && !absent.step());
    auto probe=std::make_shared<Probe>();
    StepEngine* engine=nullptr;
    LocalDebugSession session([&] {
        auto result=std::make_unique<StepEngine>(probe);
        engine=result.get(); return result;
    });
    assert(session.configure(fixture::options()) && session.start());
    assert(!session.can_step() && !session.step() && engine->steps==0);
    probe->batches.push_back({{fixture::stopped()},State::stopped,{}});
    assert(session.poll() && session.can_step());
    engine->supported=false;
    assert(!session.can_step() && !session.step() && engine->steps==0);
    assert(session.error().find("unavailable")!=std::string::npos);
    engine->supported=true;
    probe->threads={{88,"other"}};
    assert(!session.can_step() && !session.step() && engine->steps==0);
    probe->threads.clear();
    assert(!session.can_step() && !session.step() && engine->steps==0);
    probe->threads={{88,"other"},{77,"owned-main"}};
    assert(session.can_step());
    engine->step_fails=true;
    const auto revision=session.revision();
    assert(!session.step() && engine->steps==1 && engine->stepped_thread==77);
    assert(session.state()==State::stopped && session.error()=="Step failed" && session.revision()!=revision);
    engine->step_fails=false;
    assert(session.step() && engine->steps==2 && engine->stepped_thread==77);
    assert(session.state()==State::running && session.error().empty() && !session.can_step());
    probe->batches.push_back({{fixture::stopped()},State::stopped,{}});
    assert(session.poll() && session.can_step());
    assert(session.stop() && session.stop_requested());
    assert(!session.can_step() && !session.step() && engine->steps==2);
}
void actual_engine_commands_and_polled_state_are_distinct() {
    auto probe=std::make_shared<Probe>();
    LocalDebugSession session(fixture::factory(probe));
    assert(session.configure(fixture::options()) && session.can_start());
    assert(!probe->factories && !probe->launches && !session.process_id());
    assert(session.start() && probe->factories==1 && probe->launches==1);
    assert(probe->launched.arguments==fixture::options().arguments && probe->launched.stop_on_entry);
    assert(session.state()==State::running && !session.can_resume() && session.process_id()==1001);
    assert(session.pause() && session.pause_requested() && session.state()==State::running);
    assert(probe->pauses==1 && !session.can_pause());
    probe->batches.push_back({{fixture::stopped(),fixture::output("hello\n")},State::stopped,{}});
    assert(session.poll() && session.state()==State::stopped && session.stopped_thread()==77);
    assert(!session.pause_requested() && session.output()=="hello\n" && session.can_resume());
    assert(session.resume() && probe->resumes==1 && probe->resumed_thread==77);
    assert(session.state()==State::running);
    assert(session.stop() && probe->terminations==1 && session.stop_requested());
    assert(session.state()==State::running && !session.exit_code() && !session.can_start());
    probe->batches.push_back({{fixture::output("goodbye\n","stderr"),fixture::exited(7)},State::exited,{}});
    assert(session.poll() && session.state()==State::exited && session.exit_code()==7);
    assert(!session.stop_requested() && session.can_start() && session.output()=="hello\ngoodbye\n");
    assert(session.last_output_channel()=="stderr");
    assert(session.start() && probe->factories==2 && probe->destructions==1);
    assert(session.state()==State::running && !session.exit_code() && session.output().empty());
}
void errors_configuration_and_missing_events_never_become_fake_success() {
    LocalDebugSession absent;
    assert(absent.configure(fixture::options()) && !absent.start() && !absent.error().empty());
    auto probe=std::make_shared<Probe>(); probe->launch_fails=true;
    LocalDebugSession session(fixture::factory(probe));
    auto invalid=fixture::options(); invalid.program="relative-program";
    assert(!session.configure(invalid) && !probe->factories);
    assert(session.configure(fixture::options()) && !session.start());
    assert(session.state()==State::idle && !session.exit_code() && session.error()=="Launch failed");
    probe->launch_fails=false;
    assert(session.start() && probe->factories==2);
    auto replacement=fixture::options(); replacement.arguments={"different"};
    assert(!session.configure(replacement) && session.options().arguments!=replacement.arguments);
    probe->pause_fails=true;
    assert(!session.pause() && session.state()==State::running && !session.pause_requested());
    assert(session.error()=="Pause failed");
    probe->batches.push_back({{},State::exited,{}});
    assert(session.poll() && session.state()==State::exited && !session.exit_code());
    assert(session.error().find("without an exit-code event")!=std::string::npos);
    assert(!session.stop() && !session.can_stop());
}
void continue_uses_only_threads_observed_in_the_owned_engine() {
    auto probe=std::make_shared<Probe>();
    LocalDebugSession session(fixture::factory(probe));
    assert(session.configure(fixture::options()) && session.start());
    auto stop=fixture::stopped(); stop.thread=999;
    probe->batches.push_back({{stop},State::stopped,{}});
    assert(session.poll() && session.resume() && probe->resumed_thread==77);
    probe->batches.push_back({{fixture::stopped()},State::stopped,{}});
    assert(session.poll());
    probe->threads.clear();
    const auto resumes=probe->resumes;
    assert(!session.resume() && probe->resumes==resumes && session.state()==State::stopped);
    assert(session.error().find("no stopped owned thread")!=std::string::npos);
}
void output_and_event_storage_preserve_utf8_and_report_omissions() {
    auto probe=std::make_shared<Probe>();
    LocalDebugSession session(fixture::factory(probe),SessionLimits{8,2,4});
    assert(session.configure(fixture::options()) && session.start());
    probe->batches.push_back({{fixture::output("abc\xc3\xa9"),fixture::output("\xf0\x9f\x99\x82xyz"),
        fixture::output("end")},State::running,{}});
    assert(session.poll());
    assert(session.output().size()<=8 && cx::TextView::check(session.output()));
    assert(session.dropped_output_bytes()>0 && session.events().size()==2 && session.dropped_events()==1);
    assert(session.events().front().text_truncated);
    const auto revision=session.revision();
    assert(!session.poll() && session.revision()==revision);
}
void draw(View<Workbench>& view,Scene& scene) {
    for(unsigned frame=0;frame<20;++frame) {
        scene.clear(); std::string error;
        assert(view.draw(scene,{0,0,1280,850},error) && error.empty() && scene.complete());
        if(!view.needs_frame()) return;
    }
    assert(false && "owned debug workbench layout did not settle");
}
void actual_workbench_toolbar_keys_output_and_ax_consume_the_injected_engine() {
    auto probe=std::make_shared<Probe>();
    auto session=std::make_shared<LocalDebugSession>(fixture::factory(probe));
    assert(session->configure(fixture::options()));
    DebugMaterials material; material.program="owned"; material.status="parsed"; material.format="ELF"; material.parsed=true;
    material.address_kind="elf-va"; material.lines={{0x1000,4,"main.cpp","main",1,{}}};
    auto state=WorkbenchState::create(material,"live");
    std::string error; assert(state->set_debug_session(session,error));
    View<Workbench> view{Workbench(state)}; view.bind_keys(key_bindings());
    Scene scene; draw(view,scene);
    assert(!probe->launches && !probe->factories);
    const auto start=view.tree()->clipped_bounds("live/debug-start"); assert(start);
    const Point point{start->x+start->width/2,start->y+start->height/2};
    (void)view.dispatch(PointerEvent{PointerEvent::Kind::down,point,MouseButton::left});
    assert(view.dispatch(PointerEvent{PointerEvent::Kind::up,point,MouseButton::left}).handled);
    draw(view,scene);
    assert(probe->launches==1 && state->debug_session()->state()==State::running);
    assert(view.tree()->focused_id()=="live/output/input");
    probe->batches.push_back({{fixture::stopped(),fixture::output("actual child output\n")},State::stopped,{}});
    view.update([](Workbench& model,Context<Workbench>& cx) { if(model.state()->poll_debug_session()) cx.notify(); });
    draw(view,scene);
    assert(state->session_output()->text()=="actual child output\n" && state->session_output()->read_only());
    assert(state->session_properties()->model().rows()[3].cells[1]=="1001");
    assert(view.dispatch(KeyEvent{Key::f5,true}).handled); draw(view,scene);
    assert(probe->resumes==1 && probe->resumed_thread==77);
    assert(view.dispatch(KeyEvent{Key::f6,true}).handled); draw(view,scene);
    assert(probe->pauses==1 && session->status().find("pause requested")!=std::string::npos);
    assert(view.dispatch(KeyEvent{Key::f5,true,static_cast<std::uint8_t>(Modifier::shift)}).handled); draw(view,scene);
    assert(probe->terminations==1 && session->stop_requested() && !session->exit_code());
    probe->batches.push_back({{fixture::exited(4)},State::exited,{}});
    view.update([](Workbench& model,Context<Workbench>& cx) { if(model.state()->poll_debug_session()) cx.notify(); });
    draw(view,scene);
    const auto snapshot=view.accessibility_snapshot(view.model().accessibility(100));
    bool start_button=false,output=false;
    for(const auto& [id,route]:snapshot.elements().routes) {
        if(route.element_id=="live/debug-start") {
            start_button=true; assert(snapshot.tree().find(id)->enabled);
        }
        if(route.element_id=="live/output/input") {
            output=true; assert(snapshot.tree().find(id)->value=="actual child output\n");
        }
    }
    assert(start_button && output && session->exit_code()==4);
}
}
int main() {
    step_requires_supported_stopped_owned_thread();
    workbench_steps_an_owned_stopped_thread();
    actual_engine_commands_and_polled_state_are_distinct();
    errors_configuration_and_missing_events_never_become_fake_success();
    continue_uses_only_threads_observed_in_the_owned_engine();
    output_and_event_storage_preserve_utf8_and_report_omissions();
    actual_workbench_toolbar_keys_output_and_ax_consume_the_injected_engine();
}
