// SPDX-License-Identifier: Apache-2.0
#include "projection.hpp"
#ifndef CX_TENSOR_GPUI_MODEL_TEST
#include "controller.hpp"
#include "assets.hpp"
#include <cx/gpui/window_session.hpp>
#include <cx/gpui/accessibility_updates.hpp>
#include <cx/gpui/action_keymap.hpp>
#include <cx/gpui/clipboard.hpp>

int main(int argc,char** argv) {
    using namespace cx_tensor_gpui_example;
    try {
        std::optional<cx::ipc::Endpoint> endpoint;
        for(int index=1;index<argc;++index) {
            const std::string_view option=argv[index];
            if(option=="--help") {
                std::cout<<"cx-tensor-gpui-example [--ipc-pipe NAME | --ipc-socket ABSOLUTE_PATH]\n"
                    <<"Ctrl+Enter / F5 computes; Shift+F5 cancels. Local IPC is opt-in and reads one bounded notification per click.\n";
                return 0;
            }
            if((option!="--ipc-pipe" && option!="--ipc-socket") || index+1==argc || endpoint) {
                std::cerr<<"Expected one explicit --ipc-pipe NAME or --ipc-socket ABSOLUTE_PATH\n"; return 2;
            }
            const std::string_view address=argv[++index];
            auto parsed=option=="--ipc-pipe"?cx::ipc::Endpoint::named_pipe(address):cx::ipc::Endpoint::unix_socket(address);
            if(!parsed) { std::cerr<<parsed.error().message<<'\n'; return 2; }
            endpoint=std::move(*parsed);
        }
        auto assets=application_assets();
        auto logger=std::make_shared<cx::logging::Logger>();
        auto logs=std::make_shared<cx::logging::RingSink>(128); (void)logger->add_sink(logs);
        ui::Dispatcher dispatcher(256);
        ui::View<Workbench> view(std::in_place,assets,logs,logger);
        Controller controller(dispatcher,view,std::move(endpoint));
        ui::AccessibilityUpdates accessibility(16384);
#ifdef _WIN32
        constexpr auto keys=ui::NativeKeySet::win32;
#else
        constexpr auto keys=ui::NativeKeySet::x11;
#endif
        ui::RenderOptions render; render.background=ui::rgb(0x19212b);
        ui::WindowSession session(keys,*assets->scene_resources().image_store(),ui::window_session_view(view),render);
        session.dispatcher(dispatcher,64);
        ui::ActionKeymap keymap;
        ui::ActionKeymap::BindingOptions key_options; key_options.allow_repeat=false;
        keymap.bind("ctrl-enter",ui::Action::of(Recompute{}),key_options);
        keymap.bind("f5",ui::Action::of(Recompute{}),key_options);
        keymap.bind("shift-f5",ui::Action::of(CancelCompute{}),key_options);
        session.before_input([&](const ui::InputEvent& event) {
            if(view.model().source->composing()) return ui::DispatchResult{};
            return keymap.dispatch(event,0,[&](const ui::Action& action) { return view.dispatch_action(action); });
        });
        session.after_frame([&](ui::WindowSession& window,std::string& error) {
            auto snapshot=view.accessibility_snapshot(view.model().accessibility());
            auto factory=[](std::string_view name,const ui::AccessibilityAction& request)->std::optional<ui::Action> {
                if(auto editor=ui::text_editor_accessibility_action(name,request)) return editor;
                if(name==CycleActivation::action_name) return ui::Action::of(CycleActivation{});
                if(name==Recompute::action_name) return ui::Action::of(Recompute{});
                if(name==CancelCompute::action_name) return ui::Action::of(CancelCompute{});
                if(name==SortActivation::action_name) return ui::Action::of(SortActivation{});
                if(name==ReceiveNotification::action_name) return ui::Action::of(ReceiveNotification{});
                if(name==ApplyNotification::action_name) return ui::Action::of(ApplyNotification{});
                return {};
            };
            auto transition=accessibility.replace(snapshot.tree(),view.accessibility_callback(snapshot,factory));
            if(!transition) { error="Accessibility snapshot exceeds the application node budget"; return false; }
#ifdef _WIN32
            const auto state=accessibility.view();
            if(!window.set_accessibility(*state.tree,[&accessibility,revision=state.revision](const ui::AccessibilityNode&,const ui::AccessibilityAction& action) {
                return std::holds_alternative<std::monostate>(accessibility.dispatch(revision,action));
            })) { error="Publishing the native accessibility snapshot failed"; return false; }
#else
            (void)window; // Linux retains owning snapshots; no native AX provider is claimed.
#endif
            return true;
        });
        ui::WindowOptions options; options.title="CX Tensor workbench"; options.width=1100; options.height=780;
        std::string error;
        if(!session.open(options,error)) { std::cerr<<error<<'\n'; return 1; }
        view.update([&](Workbench& app,ui::Context<Workbench>& context) {
            app.source->set_clipboard(ui::native_text_clipboard(session.native()));
            app.metadata->set_clipboard(ui::native_text_clipboard(session.native()));
            app.record("window.opened"); context.request_focus("tensor/source/input"); context.notify();
        });
        int status=0;
        while(!session.closed()) {
            controller.poll();
            if(!session.step(error)) { std::cerr<<error<<'\n'; status=1; break; }
        }
        controller.stop(); accessibility.disconnect(); session.close(); dispatcher.close();
        return status;
    } catch(const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
#endif
