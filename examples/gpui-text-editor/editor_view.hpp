#pragma once

#include "../../support/cx/gpui/text_editor_element.hpp"

namespace gpui_text_editor_demo {
using namespace cx::gpui;

struct DocumentEditor {
    std::shared_ptr<TextEditorState> editor;
    std::string error;

    Element render(Context<DocumentEditor>& context) {
        auto component=TextEditorElement("document",editor,"Document contents");
        component.h(0).grow();
        component.on_changed(context.listener(
            [](DocumentEditor& self,const TextEditorChanged& event,Context<DocumentEditor>& cx) {
                if(event.text_changed) self.error.clear();
                cx.notify();
            }));
        component.on_error(context.listener(
            [](DocumentEditor& self,const TextEditorElement::ErrorEvent& event,Context<DocumentEditor>& cx) {
                self.error=event.message; cx.notify();
            }));
        const auto position=editor->visual_position();
        auto status="Ln "+std::to_string(position.row+1)+", Col "+std::to_string(position.column+1)+
            "   "+std::to_string(editor->selection().size())+" selected bytes";
        if(!error.empty()) status+="   "+error;
        return div().id("document-app").size_full().flex_col().bg(rgb(0x171c24))
            .child(component.render())
            .child(text(std::move(status)).id("document-status").h(24).shrink(0).text_color(rgb(0xc4d0df)));
    }
};

inline DocumentEditor make_document() {
    auto editor=std::make_shared<TextEditorState>(9001,TextEditorStyle{},64U*1024U);
    (void)editor->set_text("CX multiline editor\n\nHome/End move within the current line.\n"
                           "Shift selects. Ctrl+Home/End move through the document.\n");
    (void)editor->set_selection(0,0);
    return {std::move(editor),{}};
}
}
