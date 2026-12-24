// SPDX-License-Identifier: Apache-2.0
#include "application.hpp"
#include <cx/gpui/platform_events.hpp>
#include <cx/gpui/renderer.hpp>
#include <cx/gpui/window.hpp>
#include <filesystem>
#include <fstream>
#include <iostream>

namespace {
std::expected<cx::Buffer,std::string> read_message(const std::filesystem::path& path) {
    std::ifstream file(path,std::ios::binary|std::ios::ate);
    if(!file) return std::unexpected("Could not open the selected message");
    const auto size=file.tellg();
    if(size<=0 || size>static_cast<std::streamoff>(cx::gpui::CapnpSettingsModel::message_limit))
        return std::unexpected("Selected message must contain 1 byte to 8 MiB");
    auto bytes=cx::Buffer::with_size(static_cast<std::size_t>(size));
    file.seekg(0);
    if(!file.read(reinterpret_cast<char*>(bytes.bytes().data()),static_cast<std::streamsize>(bytes.size())))
        return std::unexpected("Could not read the complete selected message");
    return bytes;
}
}
int main(int argc,char** argv) {
    using namespace cx::gpui;
    try {
        std::optional<std::filesystem::path> input,output;
        for(int index=1;index<argc;++index) {
            const std::string_view option=argv[index];
            if((option!="--input" && option!="--output") || index+1==argc) {
                std::cerr<<"Usage: gpui-model-settings [--input message.capnpbin] [--output chosen.capnpbin]\n";
                return 2;
            }
            auto& target=option=="--input"?input:output;
            if(target) { std::cerr<<"Repeated path option\n"; return 2; }
            target=std::filesystem::u8path(argv[++index]);
        }
        cx::Buffer bytes;
        if(input) {
            auto read=read_message(*input);
            if(!read) { std::cerr<<read.error()<<'\n'; return 1; }
            bytes=std::move(*read);
        }
        auto app=preferences_example::open(bytes.bytes());
        if(!app) { std::cerr<<app.error()<<'\n'; return 1; }
        CapnpSettingsView preferences("preferences",app->model,app->preview);
        if(output) preferences.on_save([path=*output](cx::Bytes message)->std::optional<std::string> {
            std::ofstream file(path,std::ios::binary|std::ios::trunc);
            if(!file) return "Could not open the selected output path";
            file.write(reinterpret_cast<const char*>(message.data()),static_cast<std::streamsize>(message.size()));
            file.flush();
            if(!file) return "Writing the selected output failed";
            return {};
        });
        View<CapnpSettingsView> view(std::move(preferences));
        std::string error;
        WindowOptions options; options.title="CX Model Preferences"; options.width=1000; options.height=620;
        auto window=Window::open(options,error);
        if(!window) { std::cerr<<error<<'\n'; return 1; }
        auto renderer=Renderer::open(window->native(),error);
        if(!renderer) { std::cerr<<error<<'\n'; return 1; }
        view.on_invalidate([&] { window->request_redraw(); });
#ifdef _WIN32
        PlatformEventAdapter adapter(NativeKeySet::win32);
#else
        PlatformEventAdapter adapter(NativeKeySet::x11);
#endif
        Size size{1000,620}; float scale=1; bool dirty=true;
        std::vector<WindowEvent> events;
        while(!window->closed()) {
            if(!window->poll(events,error)) { std::cerr<<error<<'\n'; return 1; }
            for(const auto& event:events) {
                if(event.kind==WindowEventKind::close) window->close();
                else if(event.kind==WindowEventKind::resize || event.kind==WindowEventKind::dpi) {
                    size={static_cast<float>(event.width),static_cast<float>(event.height)};
                    scale=event.scale>0?event.scale:1; dirty=true;
                } else if(event.kind==WindowEventKind::redraw) dirty=true;
                else if(event.kind==WindowEventKind::blur) { view.blur(); view.cancel_pointer(); dirty=true; }
                if(auto translated=adapter.translate(event)) (void)view.dispatch(*translated);
            }
            if(window->closed()) break;
            if((!dirty && !view.needs_frame()) || size.width<=0 || size.height<=0) continue;
            Scene frame;
            if(!view.draw(frame,{0,0,size.width,size.height},error)) { std::cerr<<error<<'\n'; return 1; }
            RenderOptions render; render.background=rgb(0x18202b); render.scale=scale;
            if(!renderer->render(frame,*app->resources->image_store(),size,render,error)) {
                std::cerr<<error<<'\n'; return 1;
            }
            dirty=false;
        }
        return 0;
    } catch(const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
