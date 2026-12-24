#include "cx/gpui/text_find_element.hpp"

#include <iostream>

int main() {
    using namespace cx::gpui;
    auto document=std::make_shared<TextEditorState>(701);
    (void)document->set_text("int main() {\n    int count = 3;\n    return count;\n}\n");
    (void)document->set_selection(0,0);
    auto find=std::make_shared<TextEditorFindState>(document,702);
    View<SearchableTextEditorView> view(SearchableTextEditorView("source",find));
    view.bind_keys({{"ctrl-f",Action::of(FindOpen{false}),"TextEditorFind"},
                    {"alt-down",Action::of(FindNext{}),"TextEditorFind"},
                    {"alt-up",Action::of(FindNext{true}),"TextEditorFind"}});
    Scene scene;
    const auto draw=[&] {
        for(unsigned frame=0;frame<10;++frame) {
            scene.clear(); std::string error;
            if(!view.draw(scene,{0,0,680,300},error)) { std::cerr<<error<<'\n'; return false; }
            if(!view.needs_frame()) return true;
        }
        std::cerr<<"Find view requested more layout frames\n"; return false;
    };
    if(!draw() || !view.focus("source/editor/input")) return 1;
    (void)view.dispatch(KeyEvent{Key::f,true,static_cast<std::uint8_t>(Modifier::control)});
    if(!draw()) return 1;
    (void)view.dispatch(TextEvent{"count"});
    if(!draw()) return 1;
    std::cout<<find->status()<<'\n';
    (void)view.dispatch(KeyEvent{Key::enter,true});
    if(!draw()) return 1;
    const auto selected=document->selection();
    std::cout<<"Selected bytes "<<selected.begin<<".."<<selected.end<<": "
             <<document->text().substr(selected.begin,selected.size())<<'\n';
    (void)view.dispatch(KeyEvent{Key::escape,true});
    if(!draw()) return 1;
    std::cout<<"Focus after Find: "<<view.tree()->focused_id()<<'\n';
}
