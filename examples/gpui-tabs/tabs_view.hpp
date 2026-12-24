#pragma once

#include "../../support/cx/gpui/tab_view_element.hpp"

namespace gpui_tabs_demo {
using namespace cx::gpui;

struct NotesPage {
    std::string key;
    std::string heading;
    std::string note;
    unsigned revisions{};

    Element render() {
        return div().id(key).size_full().flex_col().gap(12)
            .child(text(heading).id(key+"/heading").text_size(22))
            .child(text(note).id(key+"/note"))
            .child(text("Revisions: "+std::to_string(revisions)).id(key+"/revisions"));
    }
};

struct Notebook {
    std::shared_ptr<TabViewState> tabs=std::make_shared<TabViewState>();
    std::shared_ptr<NotesPage> notes;
    Tabs::Id welcome{},document{};
};

inline Notebook make_notebook() {
    Notebook notebook;
    auto welcome=std::make_shared<NotesPage>(NotesPage{
        "welcome-page","CX tabs","Choose a tab, or use Left/Right and Ctrl+Tab."});
    notebook.notes=std::make_shared<NotesPage>(NotesPage{
        "document-page","Owned content view","This model remains alive when its tab is inactive."});
    notebook.welcome=notebook.tabs->open_view("Welcome",std::move(welcome),true);
    notebook.document=notebook.tabs->open_view("Notes",notebook.notes);
    (void)notebook.tabs->select(notebook.welcome);
    return notebook;
}

inline TabView make_view(const Notebook& notebook) {
    TabViewStyle options;
    options.accessible_label="Notebook pages";
    options.header_height=40;
    return TabView("notebook",notebook.tabs,std::move(options));
}
}
