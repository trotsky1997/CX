#include "../support/cx/gpui/element_tree.hpp"
#include <cmath>
#include <cstdlib>
#include <stdexcept>
using namespace cx::gpui;
namespace {
template<class T> void require(const T& value) { if (!static_cast<bool>(value)) std::abort(); }
bool near(float a, float b) { return std::abs(a-b)<0.001f; }
}
int main() {
    {
        ElementTree tree(div().flex_row().p(10).gap(10)
            .child(div().id("left").size(20,20).grow().bg(rgb(0xff0000)))
            .child(div().id("right").size(20,20).grow()));
        tree.arrange({0,0,110,50});
        const auto left=tree.bounds("left"), right=tree.bounds("right");
        require(left && right);
        require(near(left->x,10) && near(left->y,10) && near(left->width,40) && near(left->height,20));
        require(near(right->x,60) && near(right->width,40));
    }
    {
        ElementTree tree(div().flex_row().justify_between()
            .child(div().id("half").w(percent(50)))
            .child(div().id("fixed").w(40)));
        tree.arrange({5,7,200,60});
        require(near(tree.bounds("half")->x,5) && near(tree.bounds("half")->width,100));
        require(near(tree.bounds("fixed")->x,165) && near(tree.bounds("fixed")->height,60));
    }
    {
        ElementTree tree(div().flex_row()
            .child(div().id("limited").w(20).grow().max_size({30,100}))
            .child(div().id("rest").w(20).grow()));
        tree.arrange({0,0,100,20});
        require(near(tree.bounds("limited")->width,30));
        require(near(tree.bounds("rest")->width,70));
    }
    {
        ElementTree tree(div().text_color(rgb(0x123456)).text_size(20).p(4)
            .child(text("hello\nworld").id("label")));
        tree.arrange({0,0,200,100}); Scene scene; std::string error;
        require(tree.paint(scene,error) && scene.complete());
        int texts=0;
        for (const auto& command : scene.commands()) if (const auto* draw=std::get_if<DrawText>(&command)) {
            require(draw->color.r==0x12 && draw->color.g==0x34 && draw->color.b==0x56 && near(draw->size,20));
            require(draw->text==(texts==0 ? "hello" : "world"));
            require(near(draw->position.x,4)); ++texts;
        }
        require(texts==2);
    }
    {
        ElementTree tree(div().gap(5)
            .child(div().id("absent").h(50).display(false))
            .child(div().id("invisible").h(10).visible(false))
            .child(div().id("present").h(20)));
        tree.arrange({0,0,100,100});
        require(near(tree.bounds("present")->y,15));
        require(tree.entities().hit_test({5,5})==1); // Invisible child cannot intercept input.
    }
    {
        ElementTree tree(div().bg(rgb(0xffffff)).child(text("capacity")));
        tree.arrange({0,0,100,40}); Scene scene(2); std::string error;
        require(scene.rect({{0,0,1,1},rgb(0),0}));
        require(!tree.paint(scene,error));
        require(scene.commands().size()==1 && scene.complete() && !error.empty());
    }
    {
        Rect painted{};
        ElementTree tree(div().child(Element::custom([](Size){return Size{30,15};},
            [&](Scene& scene,Rect bounds) { painted=bounds; return scene.rect({bounds,rgb(0xabcdef),0}); }).id("custom").align_self(Alignment::start)));
        tree.arrange({3,4,100,100}); Scene scene; std::string error;
        require(tree.paint(scene,error)); require(near(painted.x,3) && near(painted.width,30) && near(painted.height,15));
    }
    {
        bool duplicate=false, missing_id=false, depth=false;
        try { ElementTree tree(div().id("same").child(div().id("same"))); } catch (const std::invalid_argument&) { duplicate=true; }
        try { ElementTree tree(div().on_click([](const ClickEvent&,EventContext&){})); } catch (const std::invalid_argument&) { missing_id=true; }
        try { ElementTree tree(div().child(div().child(div())),64,1); } catch (const std::length_error&) { depth=true; }
        require(duplicate && missing_id && depth);
    }
    {
        // Cross minimum beyond available space must remain defined and clipped.
        const LayoutItem item{{10,10},{10,80},{100,100},0,1,Alignment::center};
        LayoutOptions options; options.axis=Axis::horizontal;
        const auto rectangles=layout({0,0,20,20},std::span<const LayoutItem>(&item,1),options);
        require(rectangles.size()==1 && near(rectangles[0].height,20));
    }
}
