#include "cx/gpui/go_to_line_element.hpp"

#include <iostream>

int main() {
    using namespace cx::gpui;
    auto editor=std::make_shared<TextEditorState>(1101);
    (void)editor->set_text("int main() {\n    return 42;\n}\n"); (void)editor->set_selection(0,0);
    auto find=std::make_shared<TextEditorFindState>(editor,1102);
    auto navigation=std::make_shared<TextEditorGoToLineState>(editor,1103);
    View<NavigableTextEditorView> view(NavigableTextEditorView("source",find,navigation));
    view.bind_keys({{"ctrl-g",Action::of(GoToLineOpen{}),"TextEditorNavigation"},
                   {"ctrl-f",Action::of(FindOpen{false}),"TextEditorFind"}});
    Scene scene;
    const auto frame=[&] {
        for(unsigned attempt=0;attempt<10;++attempt) {
            scene.clear(); std::string error;
            if(!view.draw(scene,{0,0,640,300},error)) { std::cerr<<error<<'\n'; return false; }
            if(!view.needs_frame()) return true;
        }
        return false;
    };
    if(!frame() || !view.focus("source/editor/input")) return 1;
    (void)view.dispatch(KeyEvent{Key::g,true,static_cast<std::uint8_t>(Modifier::control)});
    if(!frame()) return 1;
    (void)view.dispatch(TextEvent{"2:5"});
    (void)view.dispatch(KeyEvent{Key::enter,true});
    if(!frame()) return 1;
    std::cout<<"Caret byte "<<editor->caret()<<", focus "<<view.tree()->focused_id()<<'\n';
    (void)view.dispatch_action(Action::of(FindOpen{false}));
    if(!frame()) return 1;
    (void)view.dispatch(TextEvent{"return"});
    if(!frame()) return 1;
    std::cout<<find->status()<<'\n';
}
