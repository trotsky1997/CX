#include "../support/cx/gpui/owned_image_element.hpp"

#include <array>
#include <cassert>
#include <cmath>

using namespace cx::gpui;
namespace {
const std::array pixels={std::byte{255},std::byte{0},std::byte{0},std::byte{255},
                         std::byte{0},std::byte{255},std::byte{0},std::byte{255}};
bool near(float a,float b) { return std::fabs(a-b)<0.001f; }
void owning_store_budget_element_and_copied_scene_lifetimes_are_real() {
    auto store=std::make_shared<ImageStore>(16,4);
    std::uint64_t id{};
    Scene frame;
    {
        auto image=OwnedImage::create(store,2,1,pixels);
        assert(image && store->bytes()==8);
        id=image->id();
        assert(!store->erase(id));
        store->clear();
        assert(store->find(id) && store->bytes()==8);
        auto element=OwnedImageElement("image",*image,"Preview").size(100,100).render();
        ElementTree tree(std::move(element)); tree.arrange({0,0,100,100});
        std::string error;
        assert(tree.paint(frame,error) && error.empty() && frame.complete());
        assert(frame.owned_image_store()==store.get());
        image.reset();
        assert(store->find(id));
    }
    assert(store->find(id)); // The painted frame survives its ElementTree.
    Scene copy(frame);
    frame.clear();
    assert(store->find(id));
    copy.clear();
    assert(!store->find(id) && store->bytes()==0);
    auto replacement=OwnedImage::create(store,2,1,pixels);
    assert(replacement && replacement->id()!=id);
}
void asset_pack_and_encoded_input_become_owned_pixels() {
    auto store=std::make_shared<ImageStore>();
    std::optional<OwnedImage> image;
    {
        AssetPack pack;
        std::string ppm="P6\n2 1\n255\n";
        const std::array rgb={char(255),char(0),char(0),char(0),char(255),char(0)};
        ppm.append(rgb.data(),rgb.size());
        const auto encoded=std::as_bytes(std::span(ppm.data(),ppm.size()));
        assert(pack.add_image("preview.ppm",encoded));
        image=OwnedImage::from_asset(store,pack,"preview.ppm");
        assert(image && image->image()->width==2 && image->image()->rgba.size()==8);
        assert(!OwnedImage::from_asset(store,pack,"missing"));
    }
    assert(image && image->image()->rgba[0]==std::byte{255});
    const auto id=image->id();
    image.reset(); assert(!store->find(id) && store->bytes()==0);
    assert(!OwnedImage::from_encoded(store,std::span<const std::byte>{}));
    auto small=std::make_shared<ImageStore>(4,1);
    assert(!OwnedImage::create(small,2,1,pixels) && small->bytes()==0);
}
void contain_cover_stretch_clips_and_opacity_emit_real_scene_commands() {
    const auto contain=image_fit_bounds({2,1},{10,20,100,100},ImageFit::contain);
    const auto cover=image_fit_bounds({2,1},{10,20,100,100},ImageFit::cover);
    const auto stretch=image_fit_bounds({2,1},{10,20,100,100},ImageFit::stretch);
    assert(contain && near(contain->x,10) && near(contain->y,45) && near(contain->height,50));
    assert(cover && near(cover->x,-40) && near(cover->width,200) && near(cover->height,100));
    assert(stretch && near(stretch->width,100) && near(stretch->height,100));
    assert(!image_fit_bounds({0,1},{0,0,10,10},ImageFit::contain));
    auto store=std::make_shared<ImageStore>();
    auto image=OwnedImage::create(store,2,1,pixels);
    assert(image);
    auto component=OwnedImageElement("picture",*image,"Two pixels").size(100,100).fit(ImageFit::cover).opacity(0.5f);
    const auto root=component.render();
    ElementTree tree(root); tree.arrange({0,0,100,100});
    Scene frame; std::string error;
    assert(tree.paint(frame,error) && frame.complete());
    bool drawn=false;
    for(const auto& command:frame.commands()) if(const auto* draw=std::get_if<DrawImage>(&command)) {
        drawn=true; assert(near(draw->bounds.x,-50) && near(draw->bounds.width,200) && near(draw->opacity,0.5f));
    }
    assert(drawn);
    auto wrapped=div().id("owner").size_full().child(root);
    ElementTree wrapped_tree(wrapped); wrapped_tree.arrange({0,0,100,100});
    const auto image_metadata=component.accessibility(2);
    const auto snapshot=build_element_accessibility(wrapped,wrapped_tree,[image_metadata](const Element& element)
        ->std::optional<ElementAccessibilityMetadata> {
        if(element.id()=="owner") { ElementAccessibilityMetadata item; item.id=1; item.role=AccessibilityRole::Group; return item; }
        return image_metadata(element);
    });
    assert(snapshot.tree.find(2)->role==AccessibilityRole::Image && snapshot.tree.find(2)->label=="Two pixels");
}
void image_store_identity_and_failed_paint_keep_frame_ownership_transactional() {
    auto first=std::make_shared<ImageStore>(),second=std::make_shared<ImageStore>();
    auto a=OwnedImage::create(first,2,1,pixels),b=OwnedImage::create(second,2,1,pixels);
    assert(a && b && a->id()==b->id());
    Scene frame;
    assert(frame.image_owned({{0,0,10,10},a->id(),1},a->store(),a->lease()));
    const auto commands=frame.commands().size();
    assert(!frame.image_owned({{0,0,10,10},b->id(),1},b->store(),b->lease()));
    assert(frame.commands().size()==commands && frame.owned_image_store()==first.get());
    ImageStore independent(*first);
    independent.clear();
    assert(independent.bytes()==0 && first->bytes()==8);
    bool rejected=false;
    try { *first=ImageStore{}; } catch(const std::logic_error&) { rejected=true; }
    assert(rejected && first->find(a->id()));
    ElementTree tree(OwnedImageElement("image",*b).size_full().render());
    tree.arrange({0,0,100,100});
    std::string error;
    assert(!tree.paint(frame,error) && !error.empty());
    assert(frame.commands().size()==commands && frame.complete() && frame.owned_image_store()==first.get());
    Scene limited(1);
    assert(limited.rect({{0,0,1,1},{0,0,0,255},0}));
    assert(!limited.image_owned({{0,0,1,1},a->id(),1},a->store(),a->lease()));
    assert(!limited.owned_image_store());
}
void ready_image_view_replaces_resources_without_invalidating_old_frames() {
    auto store=std::make_shared<ImageStore>();
    auto a=OwnedImage::create(store,2,1,pixels);
    const auto old=a->id();
    Scene frame;
    {
        View<ImageView> view(ImageView("image",*a,"Preview"));
        a.reset();
        std::string error; assert(view.draw(frame,{0,0,100,100},error));
        auto b=OwnedImage::create(store,2,1,pixels);
        assert(b);
        view.update([&](ImageView& model,Context<ImageView>& cx) {
            model.set_image(*b); model.set_fit(ImageFit::stretch); cx.notify();
        });
        Scene next;
        assert(view.draw(next,{0,0,100,100},error));
        assert(store->find(old)); // Previous Scene still owns the old allocation.
    }
    assert(store->find(old) && store->bytes()==8);
    frame.clear(); assert(store->bytes()==0);
}
}
int main() {
    owning_store_budget_element_and_copied_scene_lifetimes_are_real();
    asset_pack_and_encoded_input_become_owned_pixels();
    contain_cover_stretch_clips_and_opacity_emit_real_scene_commands();
    image_store_identity_and_failed_paint_keep_frame_ownership_transactional();
    ready_image_view_replaces_resources_without_invalidating_old_frames();
}
