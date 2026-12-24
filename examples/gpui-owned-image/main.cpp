#include "cx/gpui/owned_image_element.hpp"
#include "cx/gpui/renderer.hpp"
#include "cx/gpui/window.hpp"
#include "cx/gpui/platform_events.hpp"

#include <array>
#include <iostream>

namespace {
using namespace cx::gpui;
std::optional<OwnedImage> load_asset(const std::shared_ptr<ImageStore>& store) {
    AssetPack pack;
    std::string ppm="P6\n2 2\n255\n";
    const std::array rgb={char(230),char(65),char(65),char(50),char(170),char(90),
                         char(55),char(100),char(220),char(245),char(190),char(40)};
    ppm.append(rgb.data(),rgb.size());
    if(!pack.add_image("preview.ppm",std::as_bytes(std::span(ppm.data(),ppm.size())))) return {};
    return OwnedImage::from_asset(store,pack,"preview.ppm");
}
struct Preview {
    std::shared_ptr<ImageStore> store;
    std::optional<OwnedImage> image;
    ImageFit fit{ImageFit::contain};
    explicit Preview(std::shared_ptr<ImageStore> store):store(std::move(store)),image(load_asset(this->store)) {
        if(!image) throw std::runtime_error("cannot load embedded preview asset");
    }
    Element render(Context<Preview>& cx) {
        auto root=div().id("image-preview").size_full().flex_col().focusable().bg(rgb(0x18202b))
            .text_color(rgb(0xeef3fa));
        if(image) root.child(OwnedImageElement("picture",*image,"Four-color preview")
            .w_full().h(0).grow().fit(fit).render());
        else root.child(text("Image removed. Press Enter to reload.").id("empty").w_full().h(0).grow());
        root.child(text("Space: fit   Delete: remove image   Enter: reload").id("help").w_full().h(28).shrink(0));
        root.on_input(cx.listener([](Preview& self,const InputEvent& event,Context<Preview>& cx) {
            const auto* key=std::get_if<KeyEvent>(&event);
            if(!key || !key->pressed || key->repeat || key->modifiers) return;
            if(key->key==Key::space)
                self.fit=self.fit==ImageFit::contain?ImageFit::cover:self.fit==ImageFit::cover?ImageFit::stretch:ImageFit::contain;
            else if(key->key==Key::delete_key) self.image.reset();
            else if(key->key==Key::enter) {
                if(!self.image) self.image=load_asset(self.store);
            } else return;
            cx.notify(); cx.prevent_default(); cx.stop_propagation();
        }));
        return root;
    }
};
}

int main() {
    using namespace cx::gpui;
    try {
        auto images=std::make_shared<ImageStore>();
        View<Preview> view(std::in_place,images);
        std::string error;
        WindowOptions options; options.title="GPUI Owned Image"; options.width=640; options.height=400;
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
        Size size{640,400}; float scale=1; bool dirty=true,focused=false;
        std::vector<WindowEvent> events;
        while(!window->closed()) {
            if(!window->poll(events,error)) { std::cerr<<error<<'\n'; return 1; }
            for(const auto& event:events) {
                if(event.kind==WindowEventKind::close) window->close();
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
            if((!dirty && !view.needs_frame()) || size.width<=0 || size.height<=0) continue;
            Scene frame;
            if(!view.draw(frame,{0,0,size.width,size.height},error)) { std::cerr<<error<<'\n'; return 1; }
            if(!focused) focused=view.focus("image-preview");
            RenderOptions render; render.background=rgb(0x18202b); render.scale=scale;
            if(!renderer->render(frame,*images,size,render,error)) { std::cerr<<error<<'\n'; return 1; }
            dirty=false;
        }
        return 0;
    } catch(const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
