#pragma once

#include "../../support/cx/gpui/dock_workbench_element.hpp"
#include "../../support/cx/gpui/text_editor_element.hpp"
#include "../../support/cx/gpui/data_table_element.hpp"

namespace gpui_workbench_demo {
using namespace cx::gpui;

struct Workspace {
    std::shared_ptr<DockWorkbenchState> dock;
    std::shared_ptr<TextEditorState> editor;
    std::shared_ptr<DataTableState> variables;
};

inline Workspace make_workspace() {
    Workspace workspace;
    workspace.dock=std::make_shared<DockWorkbenchState>();
    workspace.editor=std::make_shared<TextEditorState>(4001);
    (void)workspace.editor->set_text("int main() {\n    int answer = 42;\n    return answer;\n}\n");
    (void)workspace.editor->set_selection(0,0);
    workspace.variables=std::make_shared<DataTableState>(
        std::vector<DataTableColumn>{{"Name",120,80,200},{"Value",100,60,180}},
        std::vector<DataTableRow>{{1,{"answer","42"}},{2,{"argc","1"}}},26,180,1);
    (void)workspace.dock->register_panel(DockPanel("project.files","Files",
        div().id("project-files").size_full().flex_col().gap(8).text_color(rgb(0xe9eff8))
            .child(text("CX IDE").id("project-title"))
            .child(text("main.cpp").id("project-main"))
            .child(text("cx.toml").id("project-manifest")),false,true),DockRegion::left);
    (void)workspace.dock->register_panel(DockPanel("editor.main","main.cpp",
        [editor=workspace.editor](const DockPanelContext& context) {
            auto component=TextEditorElement("main-source",editor,"main.cpp source");
            component.on_changed([context](const TextEditorChanged&,EventContext&) { context.notify(); });
            return component.render();
        }),DockRegion::center);
    (void)workspace.dock->register_panel(DockPanel("debug.variables","Variables",
        [variables=workspace.variables](const DockPanelContext& context) {
            auto component=DataTableElement("debug-variables",variables);
            component.on_changed([context](const DataTableChanged&,EventContext&) { context.notify(); });
            return component.render();
        }),DockRegion::right);
    (void)workspace.dock->register_panel(DockPanel("debug.console","Debug console",
        text("Stopped at main.cpp:2\nanswer = 42")),DockRegion::bottom);
    (void)workspace.dock->register_panel(DockPanel("debug.breakpoints","Breakpoints",
        text("main.cpp:2")),DockRegion::right,false);
    (void)workspace.dock->activate_panel("editor.main");
    return workspace;
}
}
