#include "cx/gpui/owned_image_element.hpp"
#include "cx/gpui/platform_events.hpp"
#include "cx/gpui/renderer.hpp"

#include <array>
#include <iostream>
#include <stdexcept>

namespace {
using namespace cx::gpui;
struct DeviceView {
    std::optional<OwnedImage> picture;
    bool discard_requested{};
    std::uint64_t generation{};
    explicit DeviceView(const std::shared_ptr<ImageStore>& images) {
        const std::array pixels={std::byte{235},std::byte{75},std::byte{40},std::byte{255},
            std::byte{40},std::byte{180},std::byte{90},std::byte{140},
            std::byte{45},std::byte{90},std::byte{230},std::byte{255},
            std::byte{245},std::byte{210},std::byte{35},std::byte{255}};
        auto image=OwnedImage::create(images,2,2,pixels);
        if(!image) throw std::runtime_error("could not create the owned preview");
        picture=*image;
    }
    Element render(Context<DeviceView>& cx) {
        auto root=div().id("device").size_full().flex_col().gap(8).p(12).focusable()
            .bg(rgb(0x182538)).text_color(rgb(0xf0f4fa));
        root.child(text("Direct2D target generation "+std::to_string(generation)).id("title").h(26).shrink(0));
        root.child(OwnedImageElement("picture",*picture,"Retained CPU pixels across target replacement")
            .w_full().h(0).grow().fit(ImageFit::cover).render());
        root.child(text("Scene text and nested image clips are replayed after target recreation.")
            .id("description").w_full().h(28).shrink(0));
        root.child(div().id("reset").w(220).h(34).shrink(0).bg(rgb(0x345c88))
            .child(text("Recreate drawing target").id("reset/label"))
            .on_click(cx.listener([](DeviceView& self,const ClickEvent& click,Context<DeviceView>& cx) {
                if(click.button==MouseButton::left) { self.discard_requested=true; cx.notify(); }
            })));
        root.child(text("Space: recreate resources. Native resize/DPI events retain logical coordinates.")
            .id("help").w_full().h(28).shrink(0));
        root.on_input(cx.listener([](DeviceView& self,const InputEvent& event,Context<DeviceView>& cx) {
            if(const auto* key=std::get_if<KeyEvent>(&event);key && key->pressed && !key->repeat &&
               !key->modifiers && key->key==Key::space) {
                self.discard_requested=true; cx.notify(); cx.prevent_default(); cx.stop_propagation();
            }
        }));
        return root;
    }
};
}
int main() {
    using namespace cx::gpui;
    try {
        auto images=std::make_shared<ImageStore>();
        View<DeviceView> view(std::in_place,images);
        std::string error;
        auto window=Window::open(WindowOptions{"GPUI D2D target lifecycle",640,420},error);
        if(!window) { std::cerr<<error<<'\n'; return 1; }
        auto renderer=Renderer::open(window->native(),error);
        if(!renderer) { std::cerr<<error<<'\n'; return 1; }
        view.on_invalidate([&] { window->request_redraw(); });
        PlatformEventAdapter adapter(NativeKeySet::win32);
        Size size{640,420}; float scale=1; bool dirty=true,focused=false;
        std::vector<WindowEvent> events;
        while(!window->closed()) {
            if(!window->poll(events,error)) { std::cerr<<error<<'\n'; return 1; }
            for(const auto& event:events) {
                if(event.kind==WindowEventKind::close) { window->close(); break; }
                if(event.kind==WindowEventKind::resize || event.kind==WindowEventKind::dpi) {
                    size={static_cast<float>(event.width),static_cast<float>(event.height)};
                    scale=event.scale>0?event.scale:1; dirty=true;
                } else if(event.kind==WindowEventKind::redraw) dirty=true;
                else if(event.kind==WindowEventKind::blur) { view.blur(); view.cancel_pointer(); dirty=true; }
                if(auto input=adapter.translate(event)) (void)view.dispatch(*input);
            }
            if(window->closed()) break;
            if(view.model().discard_requested) {
                if(!renderer->discard_resources(error)) { std::cerr<<error<<'\n'; return 1; }
                view.update([](DeviceView& model,Context<DeviceView>& cx) { model.discard_requested=false; cx.notify(); });
                dirty=true;
            }
            if((!dirty && !view.needs_frame()) || size.width<=0 || size.height<=0) continue;
            Scene frame;
            if(!view.draw(frame,{0,0,size.width,size.height},error)) { std::cerr<<error<<'\n'; return 1; }
            if(!focused) focused=view.focus("device");
            RenderOptions options; options.scale=scale; options.background=rgb(0x182538);
            if(!renderer->render(frame,*images,size,options,error)) { std::cerr<<error<<'\n'; return 1; }
            if(const auto resources=renderer->resource_state();resources && resources->target_generation!=view.model().generation)
                view.update([generation=resources->target_generation](DeviceView& model,Context<DeviceView>& cx) {
                    model.generation=generation; cx.notify();
                });
            dirty=false;
        }
    } catch(const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
