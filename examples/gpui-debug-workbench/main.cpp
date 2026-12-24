// SPDX-License-Identifier: Apache-2.0
#include "cxdbg_gpui_workbench.hpp"
#include "cx/gpui/renderer.hpp"
#include "cx/gpui/window.hpp"
#include "cx/gpui/platform_events.hpp"
#include "cx/gpui/image.hpp"
#include "cx/gpui/clipboard.hpp"

#include <iostream>
#include <stdexcept>

namespace {
int run(int argc,char** argv) {
    using namespace cx;
    using namespace cx::gpui;
    using namespace cx::debug::gpui_workbench;
    if(argc<3) {
        std::cerr<<"usage: cxdbg-gpui-workbench <workspace-root> <program-relative-path> [symbols-relative-path] [-- program-args...]\n";
        return 2;
    }
    int next=3; std::optional<Path> symbols;
    if(next<argc && std::string_view(argv[next])!="--") symbols=path(argv[next++]);
    Strings arguments;
    if(next<argc) {
        if(std::string_view(argv[next++])!="--") {
            std::cerr<<"Program arguments follow an explicit --\n"; return 2;
        }
        for(;next<argc;++next) arguments.emplace_back(argv[next]);
    }
    const Path root=fs::absolute(path(argv[1]));
    const auto materials=debug::load_debug_materials(root,path(argv[2]),symbols);
    View<Workbench> view(std::in_place,materials);
    auto session=std::make_shared<debug::gpui_session::LocalDebugSession>([] { return debug::make_local_engine(); });
    debug::LaunchOptions launch;
    launch.program=fs::canonical(root/path(argv[2])); launch.directory=fs::canonical(root);
    launch.arguments=std::move(arguments); launch.stop_on_entry=true;
    if(!session->configure(std::move(launch))) { std::cerr<<session->error()<<'\n'; return 2; }
    view.update([&](Workbench& model,Context<Workbench>& cx) {
        std::string error;
        if(!model.state()->set_debug_session(session,error)) throw std::runtime_error(error);
        cx.notify();
    });
    view.bind_keys(key_bindings());
    std::string error;
    WindowOptions options; options.title="CXDBG Materials Workbench"; options.width=1280; options.height=850;
    auto window=Window::open(options,error);
    if(!window) { std::cerr<<error<<'\n'; return 1; }
    view.update([native=window->native()](Workbench& model) {
        model.state()->set_clipboard(native_text_clipboard(native));
    });
    auto renderer=Renderer::open(window->native(),error);
    if(!renderer) { std::cerr<<error<<'\n'; return 1; }
    view.on_invalidate([&] { window->request_redraw(); });
#ifdef _WIN32
    PlatformEventAdapter adapter(NativeKeySet::win32);
#else
    PlatformEventAdapter adapter(NativeKeySet::x11);
#endif
    Size size{1280,850}; float scale=1; bool dirty=true,focused=false;
    std::vector<WindowEvent> events;
    while(!window->closed()) {
        if(!window->poll(events,error)) { std::cerr<<error<<'\n'; return 1; }
        for(const auto& event:events) {
            if(event.kind==WindowEventKind::close) {
                view.update([](Workbench& model) {
                    if(model.state()->debug_session()->can_stop())
                        (void)model.state()->apply_action(Action::of(StopDebugSession{}));
                });
                window->close(); break;
            }
            else if(event.kind==WindowEventKind::resize) {
                size={static_cast<float>(event.width),static_cast<float>(event.height)};
                scale=event.scale>0?event.scale:1; dirty=true;
            } else if(event.kind==WindowEventKind::dpi) {
                size={static_cast<float>(event.width),static_cast<float>(event.height)};
                scale=event.scale>0?event.scale:1; dirty=true;
            }
            else if(event.kind==WindowEventKind::redraw) dirty=true;
            else if(event.kind==WindowEventKind::blur) { view.blur(); view.cancel_pointer(); dirty=true; }
            if(auto input=adapter.translate(event)) (void)view.dispatch(*input);
        }
        if(window->closed()) break;
        view.update([](Workbench& model,Context<Workbench>& cx) {
            if(model.state()->poll_debug_session()) cx.notify();
        });
        if((!dirty && !view.needs_frame()) || size.width<=0 || size.height<=0) continue;
        Scene scene;
        if(!view.draw(scene,{0,0,size.width,size.height},error)) { std::cerr<<error<<'\n'; return 1; }
        if(!focused) focused=view.focus(view.model().state()->key()+"/lines");
#ifdef _WIN32
        if(!view.needs_frame()) {
            auto accessibility=view.accessibility_snapshot(view.model().accessibility(100));
            auto callback=view.accessibility_callback(accessibility,
                [&view](std::string_view name,const AccessibilityAction& action) {
                    return view.model().accessibility_action(name,action);
                });
            if(!window->set_accessibility(accessibility.tree(),std::move(callback))) {
                std::cerr<<"Could not update the CXDBG accessibility root\n"; return 1;
            }
        }
#endif
        RenderOptions render; render.background=rgb(0x171c24); render.scale=scale;
        if(!renderer->render(scene,ImageStore{},size,render,error)) { std::cerr<<error<<'\n'; return 1; }
        dirty=false;
    }
    return 0;
}
}
int main(int argc,char** argv) {
    try { return run(argc,argv); }
    catch(const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
