// SPDX-License-Identifier: Apache-2.0
#include "../examples/cx-tensor-gpui/application.hpp"
#include "../examples/cx-tensor-gpui/assets.hpp"
#include <cx/gpui/window_session.hpp>
#include <cx/gpui/accessibility_updates.hpp>
#include <cx/gpui/async_view_updates.hpp>
#include <cassert>
#include <thread>
#include <iostream>

namespace {
using namespace cx_tensor_gpui_example;
struct Fixture {
    std::shared_ptr<cx::logging::Logger> logger=std::make_shared<cx::logging::Logger>();
    std::shared_ptr<cx::logging::RingSink> logs=std::make_shared<cx::logging::RingSink>(16);
    Fixture() { assert(logger->add_sink(logs)); }
    Workbench model() { return Workbench(application_assets(),logs,logger); }
};
void tensor_projection_and_failures() {
    auto result=compute_activation("0 2\n-2 1");
    assert(result && result->rows.size()==2 && result->columns.size()==5);
    assert(result->rows[0].cells[1]=="0.000000" && result->rows[0].cells[2]=="0.500000");
    auto input=cx::tensor::decode_model_tensor_metadata_json(result->input_metadata);
    auto output=cx::tensor::decode_model_tensor_metadata_json(result->output_metadata);
    assert(input && output && input->shape==cx::tensor::Shape({2,2}));
    assert(input->parameter=="input" && output->parameter=="sigmoid");
    assert(!compute_activation("1 2\n3"));
    assert(!compute_activation("1 NaN"));
    assert(!compute_activation(""));
    assert(!compute_activation(std::string(65537,'0')));
    std::stop_source stop; stop.request_stop();
    assert(!compute_activation("0",stop.get_token()));
}
void edits_are_explicit_and_keep_undo_selection() {
    Fixture fixture; auto app=fixture.model();
    const auto before=app.source->text();
    (void)app.source->set_selection(3,5);
    const auto selection=app.source->selection();
    const auto version=app.source->document_version();
    EditNotification message{"cx.gpui.edits/1",version,{{0,2,"-8"},{3,5,"-9"}}};
    auto json=cx::model::dump_json(message); assert(json);
    app.accept(*json);
    assert(app.pending && app.source->text()==before);
    // Focus/selection do not invalidate a content protocol version.
    app.source->set_focused(true); (void)app.source->set_selection(3,5); app.source->set_focused(false);
    assert(app.source->document_version()==version);
    assert(app.apply_pending());
    assert(app.source->text().starts_with("-8 -9"));
    assert(app.source->undo()==ui::TextEditorResult::changed);
    assert(app.source->text()==before);
    assert(app.source->selection().begin==selection.begin && app.source->selection().end==selection.end);
    app.pending=message;
    assert(!app.apply_pending()); // Undo is a new content revision.
    assert(app.source->text()==before);
    app.accept(R"({"kind":"other","version":1,"edits":[]})");
    assert(!app.pending);
}
void stale_computation_retains_last_owned_table() {
    Fixture fixture; auto app=fixture.model();
    const auto version=app.source->document_version();
    assert(app.complete(0,version,compute_activation(app.source->text())));
    const auto table=app.table;
    (void)app.source->insert("5");
    app.job_id=7; app.busy=true;
    assert(!app.complete(7,version,compute_activation("0")));
    assert(!app.busy && app.table==table);
    assert(!app.complete(6,app.source->document_version(),compute_activation("0")));
    assert(app.table==table);
}
void selected_activation_worker_and_cancelled_owner_update() {
    Fixture fixture;
    ui::Dispatcher dispatcher(8);
    ui::View<Workbench> view(fixture.model());
    ui::AsyncViewUpdater<Workbench> updates(dispatcher,view);
    std::jthread worker;
    auto owner=std::this_thread::get_id();
    int applied=0;
    view.update([&](Workbench& app,ui::Context<Workbench>& context) {
        app.activation=ActivationOp::relu;
        (void)app.source->set_text("-2 3\n0 1");
        app.start=[&](std::string input,std::uint64_t generation,std::uint64_t job,ActivationOp operation) {
            worker=std::jthread([&,input=std::move(input),generation,job,operation](std::stop_token token) {
                assert(std::this_thread::get_id()!=owner);
                auto result=compute_activation(input,operation,token);
                assert(result && result->operation==ActivationOp::relu);
                auto ticket=updates.dispatch([&,result=std::move(result),generation,job](Workbench& target,ui::Context<Workbench>& ctx) mutable {
                    assert(std::this_thread::get_id()==owner);
                    assert(target.complete(job,generation,std::move(result)));
                    ++applied; ctx.notify();
                },token);
                assert(!ticket.is_done());
            });
        };
        app.cancel=[&]{(void)worker.request_stop();};
        app.begin();
        assert(app.busy); context.notify();
    });
    worker.join();
    assert(applied==0 && view.model().busy && view.model().table->model().rows().empty());
    assert(dispatcher.run_pending(1)==1);
    assert(applied==1 && !view.model().busy);
    const auto first=view.model().table;
    assert(first->model().columns()[2].title=="ReLU [0]");
    assert(first->model().rows()[0].cells[2]=="0.000000" && first->model().rows()[0].cells[4]=="3.000000");
    assert(view.model().metadata->text().find("relu")!=std::string::npos);
    view.update([](Workbench& app,ui::Context<Workbench>& ctx) {
        (void)app.source->set_text("9 9"); app.begin(); ctx.notify();
    });
    worker.join();
    assert(view.model().busy && applied==1);
    // The real selected worker finished, but its owner update has not run.
    // Cancellation invalidates the queued result without publishing stale rows.
    view.update([](Workbench& app,ui::Context<Workbench>& ctx) { app.stop(); ctx.notify(); });
    (void)dispatcher.run_pending(1);
    assert(!view.model().busy && applied==1 && view.model().table==first);
    assert(view.model().status=="Computation cancelled");
    std::cout<<"instrumentation: real selected CPU worker, owner dispatch one commit, cancelled queued update retains former owning rows\n";
}

void actual_view_owner_updates_and_snapshot() {
    Fixture fixture;
    ui::Dispatcher dispatcher(8);
    ui::View<Workbench> view(fixture.model());
    ui::AsyncViewUpdater<Workbench> updates(dispatcher,view);
    const auto owner=std::this_thread::get_id();
    std::thread producer([&] {
        auto result=compute_activation("0\n2");
        (void)updates.dispatch([result=std::move(result),owner](Workbench& app,ui::Context<Workbench>& context) mutable {
            assert(std::this_thread::get_id()==owner);
            assert(app.complete(app.job_id,app.source->document_version(),std::move(result)));
            context.notify();
        });
    });
    producer.join();
    assert(view.model().table->model().rows().empty());
    assert(dispatcher.run_pending(1)==1);
    assert(view.model().table->model().rows().size()==2);
    auto frame=ui::window_session_view(view);
    ui::Scene scene; std::string error;
    for(unsigned attempt=0;attempt<12 && frame.needs_frame();++attempt) {
        scene.clear(); assert(frame.draw(scene,{0,0,1100,780},error));
    }
    assert(!frame.needs_frame() && frame.tree()==view.tree() && !scene.commands().empty());
    auto snapshot=view.accessibility_snapshot(view.model().accessibility());
    ui::AccessibilityUpdates accessibility;
    assert(accessibility.replace(snapshot.tree(),view.accessibility_callback(snapshot)));
    assert(accessibility.view().tree);
    bool found_owned_image=false;
    for(const auto& command:scene.commands()) if(std::holds_alternative<ui::DrawImage>(command)) found_owned_image=true;
    assert(found_owned_image && scene.owned_image_store());
    // A cancelled queued owner update never mutates the model.
    std::stop_source cancel;
    auto ticket=updates.dispatch([](Workbench& app,ui::Context<Workbench>& context) {
        app.status="must not appear"; context.notify();
    },cancel.get_token());
    cancel.request_stop();
    (void)dispatcher.run_pending(1);
    assert(ticket.is_done() && ticket.status()==ui::UpdateStatus::Cancelled);
    assert(view.model().status!="must not appear");
}
}
int main() {
    tensor_projection_and_failures();
    edits_are_explicit_and_keep_undo_selection();
    stale_computation_retains_last_owned_table();
    selected_activation_worker_and_cancelled_owner_update();
    actual_view_owner_updates_and_snapshot();
}
