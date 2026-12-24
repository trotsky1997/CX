#include "../support/cx/gpui/text_field_element.hpp"

#include <cassert>

using namespace cx::gpui;
namespace {
KeyEvent command(Key key) { return {key,true,static_cast<std::uint8_t>(Modifier::control)}; }
void explicit_owning_copy_cut_paste_bounds_and_errors() {
    TextField field(1201,{},5);
    field.set_focused(true); (void)field.set_text("abc"); (void)field.set_selection(1,2);
    std::string clipboard; unsigned reads=0,writes=0;
    field.set_clipboard({
        [&](std::size_t limit)->std::expected<std::string,std::string> {
            ++reads; assert(limit==5); return clipboard;
        },
        [&](std::string_view text)->std::expected<void,std::string> { ++writes; clipboard=text; return {}; }
    });
    assert(!reads && !writes);
    assert(field.handle(command(Key::c))==TextField::Result::handled && clipboard=="b" && writes==1);
    assert(field.handle(command(Key::x))==TextField::Result::changed && field.text()=="ac" && writes==2);
    clipboard="Z";
    assert(field.handle(command(Key::v))==TextField::Result::changed && field.text()=="aZc" && reads==1);
    assert(field.handle(command(Key::z))==TextField::Result::changed && field.text()=="ac");
    const auto previous=field.text();
    clipboard="123456";
    assert(field.handle(command(Key::v))==TextField::Result::too_large && field.text()==previous);
    clipboard="x\ny";
    assert(field.handle(command(Key::v))==TextField::Result::line_break && field.text()==previous);
    clipboard=std::string("\xff",1);
    assert(field.handle(command(Key::v))==TextField::Result::invalid_utf8 && field.text()==previous);
    (void)field.set_selection(0,1);
    field.set_clipboard({{},[](std::string_view)->std::expected<void,std::string> {
        return std::unexpected("Clipboard busy");
    }});
    assert(field.handle(command(Key::x))==TextField::Result::clipboard_error);
    assert(field.text()==previous && field.selection().begin==0 && field.selection().end==1);
    assert(field.last_error()=="Clipboard busy");
}
struct Host {
    TextFieldElement field{1211,"hello"};
    unsigned edits{};
    Element render(Context<Host>& cx) {
        return div().id("root").size_full().flex_col().child(
            field.render(cx,"query",[](Host& self,const std::string&) { ++self.edits; }).w_full().h(40))
            .child(div().id("other").h(40).focusable());
    }
};
void normal_text_field_view_uses_provider_only_on_explicit_shortcuts() {
    View<Host> view(std::in_place);
    std::string clipboard; unsigned reads=0,writes=0;
    view.update([&](Host& self) {
        self.field.state()->set_clipboard({
            [&](std::size_t)->std::expected<std::string,std::string> { ++reads; return clipboard; },
            [&](std::string_view text)->std::expected<void,std::string> { ++writes; clipboard=text; return {}; }
        });
    });
    Scene scene; std::string error;
    assert(view.draw(scene,{0,0,320,120},error));
    assert(!reads && !writes && view.focus("query"));
    assert(view.dispatch(command(Key::a)).handled);
    assert(view.dispatch(command(Key::c)).handled && clipboard=="hello" && writes==1 && reads==0);
    assert(view.dispatch(command(Key::x)).handled && view.model().field.text().empty() && view.model().edits==1);
    clipboard="new";
    assert(view.dispatch(command(Key::v)).handled && reads==1);
    assert(view.model().field.text()=="new" && view.model().edits==2 && view.needs_frame());
    scene.clear(); assert(view.draw(scene,{0,0,320,120},error));
    assert(view.tree()->focused_id()=="query");
    assert(view.focus("other"));
    (void)view.dispatch(command(Key::v));
    assert(reads==1 && view.model().field.text()=="new");
}
}
int main() {
    explicit_owning_copy_cut_paste_bounds_and_errors();
    normal_text_field_view_uses_provider_only_on_explicit_shortcuts();
}
