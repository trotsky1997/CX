#include "editor_view.hpp"

#include <iostream>
#include <string>

int main() {
    using namespace cx::gpui;
    View<gpui_text_editor_demo::DocumentEditor> view(gpui_text_editor_demo::make_document());
    Scene scene;
    const auto draw=[&] {
        for(unsigned frame=0;frame<4;++frame) {
            scene.clear(); std::string error;
            if(!view.draw(scene,{0,0,640,320},error)) {
                std::cerr << error << '\n'; return false;
            }
            if(!view.needs_frame()) return true;
        }
        return false;
    };
    if(!draw() || !view.focus(text_editor_input_id("document"))) return 1;
    if(!view.dispatch(TextEvent{"Owned UTF-8 text\n"}).handled || !draw()) return 1;
    Dispatcher dispatcher(8);
    if(!view.context().post(dispatcher,[](auto& model,auto& cx) {
        (void)model.editor->insert("Posted on the UI owner thread.\n");
        cx.notify();
    })) return 1;
    (void)dispatcher.run_pending(8);
    if(!draw()) return 1;
    const auto& editor=*view.model().editor;
    const auto position=editor.visual_position();
    std::cout << "Lines: " << editor.line_count()
              << "\nCaret: " << position.row+1 << ':' << position.column+1
              << "\nScene commands: " << scene.commands().size() << '\n';
}
