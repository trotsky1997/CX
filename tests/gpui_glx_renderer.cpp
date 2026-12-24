#include "cx/gpui/renderer.hpp"
#include "cx/gpui/window.hpp"
#include "cx/gpui/owned_image_element.hpp"

#include <cstdlib>
#include <iostream>
#include <string>

int main() {
    using namespace cx::gpui;
    if (!std::getenv("DISPLAY")) return 77;
    std::string error;
    WindowOptions options; options.title="GPUI GLX renderer test"; options.width=160; options.height=120;
    auto window=Window::open(options,error);
    if (!window) { std::cerr << error << '\n'; return 77; }
    auto renderer=Renderer::open(window->native(),error);
    if (!renderer) { std::cerr << error << '\n'; return 77; }
    if (renderer->backend_name()!="x11-glx-legacy") return 1;
    Scene scene;
    if (!scene.rect({{0,0,160,120},{20,30,40,255},0}) ||
        !scene.rect({{12,12,80,60},{220,40,70,255},8}) ||
        !scene.push_clip({{20,20,60,40}}) ||
        !scene.rect({{0,0,100,100},{30,180,90,180},0}) ||
        !scene.pop_clip() ||
        !scene.text({{12,100},"GLX ASCII",{255,255,255,255},14})) return 1;
    if (!renderer->render(scene,ImageStore{},Size{160,120},RenderOptions{},error)) {
        std::cerr << error << '\n'; return error.find("GLX")!=std::string::npos ? 77 : 1;
    }
    auto store=std::make_shared<ImageStore>();
    Scene image_frame;
    std::uint64_t id{};
    {
        const std::array pixels={std::byte{255},std::byte{0},std::byte{0},std::byte{255}};
        auto image=OwnedImage::create(store,1,1,pixels);
        if(!image) return 1;
        id=image->id();
        ElementTree tree(OwnedImageElement("image",*image).size(40,40).render());
        tree.arrange({0,0,160,120});
        if(!tree.paint(image_frame,error)) return 1;
    }
    if(!store->find(id) || !renderer->render(image_frame,*store,{160,120},RenderOptions{},error) ||
       renderer->resident_image_count()!=1) return 1;
    ImageStore wrong_store;
    if(renderer->render(image_frame,wrong_store,{160,120},RenderOptions{},error) ||
       error.find("another ImageStore")==std::string::npos) return 1;
    image_frame.clear();
    if(store->find(id) || store->bytes()!=0) return 1;
    Scene empty_frame;
    if(!renderer->render(empty_frame,*store,{160,120},RenderOptions{},error) ||
       renderer->resident_image_count()!=0) return 1;
    return 0;
}
