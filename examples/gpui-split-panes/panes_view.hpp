#pragma once

#include "../../support/cx/gpui/split_view_element.hpp"

namespace gpui_split_panes_demo {
using namespace cx::gpui;

struct NotesPane {
    std::string key,title,description;
    Element render() {
        return div().id(key).size_full().flex_col().p(16).gap(12).text_color(rgb(0xe9eef5))
            .child(text(title).id(key+"/title").text_size(22))
            .child(text(description).id(key+"/description"));
    }
};

inline std::shared_ptr<SplitViewState> make_workspace() {
    auto files=std::make_shared<NotesPane>(NotesPane{
        "files-content","Files","This pane's model stays owned while the first pane is collapsed."});
    auto document=std::make_shared<NotesPane>(NotesPane{
        "document-content","Document","Drag the divider. Arrow keys resize; Home/End use the bounds."});
    SplitView geometry;
    geometry.first_extent=220;
    geometry.first_min=120;
    geometry.second_min=160;
    geometry.divider_width=8;
    return std::make_shared<SplitViewState>(
        SplitPane::own_view("Files",std::move(files)),
        SplitPane::own_view("Document",std::move(document)),geometry);
}
}
