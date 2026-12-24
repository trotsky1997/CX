#include "cx/gpui/owned_image_element.hpp"
#include "cx/gpui/renderer.hpp"
#include "cx/gpui/window.hpp"

#include <array>
#include <cassert>

using namespace cx::gpui;
namespace {
struct NativePanel {
    std::optional<OwnedImage> picture;
    explicit NativePanel(const std::shared_ptr<ImageStore>& store) {
        const std::array pixels={
            std::byte{255},std::byte{30},std::byte{20},std::byte{255},
            std::byte{20},std::byte{200},std::byte{60},std::byte{128},
            std::byte{40},std::byte{70},std::byte{220},std::byte{255},
            std::byte{240},std::byte{220},std::byte{20},std::byte{255}};
        picture=OwnedImage::create(store,2,2,pixels);
        assert(picture);
    }
    Element render(Context<NativePanel>&) {
        return div().id("native").size_full().flex_col().bg(rgb(0x172335))
            .child(OwnedImageElement("picture",*picture).w_full().h(30).shrink(0).fit(ImageFit::cover).render())
            .child(text("D2D e\xcc\x81 -- a long unwrapped source line").id("label").w_full().h(20).shrink(0)
                .text_color(rgb(0xf0f4fa)));
    }
};
void draw(View<NativePanel>& view,Scene& frame,Size size) {
    for(unsigned attempt=0;attempt<6;++attempt) {
        frame.clear(); std::string error;
        assert(view.draw(frame,{0,0,size.width,size.height},error) && error.empty() && frame.complete());
        if(!view.needs_frame()) return;
    }
    assert(false && "native panel layout did not settle");
}
}
int main() {
    std::string error;
    auto window=Window::open(WindowOptions{"GPUI D2D resources",160,120},error);
    if(!window) return 77;
    auto renderer=Renderer::open(window->native(),error);
    if(!renderer) return 77;
    assert(renderer->backend_name()=="Direct2D/DirectWrite");
    const auto initial=renderer->resource_state();
    assert(initial && initial->target_generation==0 && !initial->target_ready);
    auto images=std::make_shared<ImageStore>();
    auto view=std::make_unique<View<NativePanel>>(std::in_place,images);
    const auto image_id=view->model().picture->id();
    Scene frame; draw(*view,frame,{80,60});
    RenderOptions options; options.scale=2;
    assert(renderer->render(frame,*images,{80,60},options,error) && error.empty());
    auto state=renderer->resource_state();
    assert(state && state->target_ready && state->pixel_width==160 && state->pixel_height==120);
    assert(state->scale==2 && state->completed_frames==1);
    draw(*view,frame,{128,96});
    options.scale=1.25F;
    assert(renderer->render(frame,*images,{128,96},options,error));
    state=renderer->resource_state();
    assert(state->pixel_width==160 && state->pixel_height==120 && state->scale==1.25F);
    const auto generation=state->target_generation;
    const auto completed=state->completed_frames;
    view.reset();
    assert(images->find(image_id)); // The painted Scene owns the last image lease.
    assert(renderer->discard_resources(error) && error.empty());
    assert(!renderer->resource_state()->target_ready && renderer->resource_state()->pixel_width==0);
    assert(renderer->render(frame,*images,{128,96},options,error));
    state=renderer->resource_state();
    assert(state->target_generation>generation && state->completed_frames==completed+1);
    assert(renderer->resident_image_count()==0);
    const auto before_suspend=state->completed_frames;
    assert(renderer->render(frame,*images,{0,0},options,error));
    state=renderer->resource_state();
    assert(state->suspended && state->completed_frames==before_suspend);
    assert(renderer->render(frame,*images,{128,96},options,error));
    assert(!renderer->resource_state()->suspended);
    Scene rejected;
    assert(rejected.push_clip({0,0,30,30}));
    assert(rejected.rect({{0,0,20,20},rgb(0x44aa66),0}));
    assert(rejected.text({{1,1},std::string("\xff",1),rgb(0xffffff),14}));
    assert(rejected.pop_clip() && rejected.complete());
    assert(!renderer->render(rejected,*images,{128,96},options,error) && !error.empty());
    // A rejected command inside a clip must not poison the next native frame.
    assert(renderer->render(frame,*images,{128,96},options,error) && error.empty());
    frame.clear();
    assert(!images->find(image_id) && images->bytes()==0);
    renderer.reset();
    window->close();
}
