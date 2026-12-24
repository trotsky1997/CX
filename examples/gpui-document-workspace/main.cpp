// SPDX-License-Identifier: Apache-2.0
#include <cx/gpui.hpp>
#include <cx/gpui/lsp_document_session.hpp>
#include <cx/gpui/document_diagnostics_element.hpp>
#include <array>
#include <iostream>
#include <optional>
#include <vector>

namespace {
using namespace cx::gpui;
using Json = cx::json::value;
using Object = cx::json::object;
using Array = cx::json::array;
constexpr const char* main_uri = "file:///main.cpp";

struct ChooseDocument { static constexpr std::string_view action_name="document.choose"; DocumentId id{}; };
struct CloseDocument { static constexpr std::string_view action_name="document.close"; };
struct ResolveClose { static constexpr std::string_view action_name="document.resolve-close"; DocumentCloseDecision decision{}; };

// A local fixture in LSP publishDiagnostics format. No server is connected.
Json example_publication(std::int64_t version) {
    Json diagnostic = Object{
        {"message", "Example diagnostic on the return value"},
        {"severity", 2},
        {"range", Object{
            {"start", Object{{"line", 0}, {"character", 17}}},
            {"end", Object{{"line", 0}, {"character", 18}}}
        }}
    };
    return Object{{"uri", main_uri}, {"version", version}, {"diagnostics", Array{diagnostic}}};
}

struct WorkspaceDemo {
    DocumentWorkspace workspace;
    DocumentTabsState tabs{workspace};
    WorkspaceDocumentSearch search{workspace};
    WorkspaceDocumentSearchElement search_element{workspace,search};
    DocumentOutline outline{workspace};
    std::vector<Json> notifications;
    LspDocumentSession session{workspace, [this](const Json& notification) {
        notifications.push_back(notification);
        return true;
    }};
    DocumentDiagnostics diagnostics{workspace};
    std::optional<DiagnosticNavigationTarget> navigation;
    DocumentDiagnosticsElement diagnostics_element{diagnostics, [this](const DiagnosticNavigationTarget& target) {
        if (tabs.select(target.document)) navigation=target;
    }, "workspace/diagnostics"};
    DocumentId first{},second{},closing{};
    bool session_open{};

    WorkspaceDemo() {
        auto one=workspace.open("main.cpp","int f() { return 1; }");
        auto two=workspace.open("notes.txt","Native document workspace");
        if(one)first=*one;
        if(two)second=*two;
        if(first)session_open=session.open(first,main_uri,"cpp").has_value();
        (void)search.set_query("return");
        refresh_outline();
    }

    void refresh_outline() {
        const auto* document=workspace.document(first);
        if(!document)return;
        const std::array<DocumentOutlineRecord,1> symbols{{{1,0,"f",0,document->text().size()}}};
        (void)outline.replace(first,document->version(),symbols);
    }

    void request_close() {
        const auto id=tabs.active();
        if(!id)return;
        if(id==first && session_open) {
            bool dirty=false;
            for(const auto& tab:tabs.tabs()) if(tab.id==id)dirty=tab.dirty;
            if(!dirty) {
                if(!session.close(id))return;
                session_open=false;
            }
        }
        (void)tabs.request_close(id);
        closing=tabs.close_confirmation()?id:DocumentId{};
    }

    void resolve_close(DocumentCloseDecision decision) {
        if(closing==first && session_open && decision==DocumentCloseDecision::discard) {
            if(!session.close(first))return;
            session_open=false;
        }
        (void)tabs.confirm_close(decision);
        if(!tabs.close_confirmation())closing={};
    }

    Element render(Context<WorkspaceDemo>& context) {
        auto root=div().id("workspace").size_full().flex_col().gap(8).p(12);
        root.on_action<ChooseDocument>(context.listener([](WorkspaceDemo& model,const ChooseDocument& event,Context<WorkspaceDemo>& cx) {
            (void)model.tabs.select(event.id);cx.notify();cx.prevent_default();
        }));
        root.on_action<CloseDocument>(context.listener([](WorkspaceDemo& model,const CloseDocument&,Context<WorkspaceDemo>& cx) {
            model.request_close();cx.notify();cx.prevent_default();
        }));
        root.on_action<ResolveClose>(context.listener([](WorkspaceDemo& model,const ResolveClose& event,Context<WorkspaceDemo>& cx) {
            model.resolve_close(event.decision);cx.notify();cx.prevent_default();
        }));

        auto bar=div().id("workspace/tabs").flex_row().gap(6).h(34);
        for(const auto& tab:tabs.tabs()) {
            const auto id="workspace/tab/"+std::to_string(tab.id);
            auto item=div().id(id).px(10).focusable().bg(tab.id==tabs.active()?rgb(0x385e89):rgb(0x29394a));
            auto select=context.listener([document=tab.id](WorkspaceDemo& model,const auto&,Context<WorkspaceDemo>& cx) {
                (void)model.tabs.select(document);cx.notify();
            });
            item.on_click(select);
            item.child(text(tab.title+(tab.dirty?" *":"")).id(id+"/label"));
            bar.child(std::move(item));
        }
        root.child(std::move(bar));
        auto results=div().id("workspace/search").flex_col().gap(4);
        results.child(text(search_element.accessibility_label()).id("workspace/search/label"));
        for(const auto& row:search_element.rows()) {
            const auto id=workspace_search_row_id("workspace/search",row.match);
            auto item=div().id(id).focusable().child(text(row.accessibility_label));
            item.on_click(context.listener([match=row.match](WorkspaceDemo& model,const auto&,Context<WorkspaceDemo>& cx) {
                (void)model.search_element.select(WorkspaceSearchSelectResult{match});
                cx.notify();
            }));
            results.child(std::move(item));
        }
        root.child(std::move(results));
        if(outline.status()==DocumentOutlineStatus::current) {
            const auto* symbol=outline.record(1);
            if(symbol) {
                auto item=div().id("workspace/outline/f").focusable().child(text(symbol->label));
                item.on_click(context.listener([](WorkspaceDemo& model,const auto&,Context<WorkspaceDemo>& cx) {
                    if(model.outline.select(1))(void)model.tabs.select(model.first);
                    cx.notify();
                }));
                root.child(std::move(item));
            }
        }
        if(const auto* document=workspace.active_document())
            root.child(text(document->text()).id("workspace/document").grow());
        root.child(diagnostics_element.render());
        if(tabs.close_confirmation()) {
            auto dialog=div().id("workspace/confirm").flex_col().gap(6);
            dialog.child(text("Discard unsaved changes?").id("workspace/confirmation-text"));
            auto cancel=div().id("workspace/keep").focusable().child(text("Keep document"));
            cancel.on_click(context.listener([](WorkspaceDemo& model,const auto&,Context<WorkspaceDemo>& cx) {
                model.resolve_close(DocumentCloseDecision::cancel);cx.notify();
            }));
            auto discard=div().id("workspace/discard").focusable().child(text("Discard changes"));
            discard.on_click(context.listener([](WorkspaceDemo& model,const auto&,Context<WorkspaceDemo>& cx) {
                model.resolve_close(DocumentCloseDecision::discard);cx.notify();
            }));
            dialog.child(std::move(cancel)).child(std::move(discard));
            root.child(std::move(dialog));
        }
        return root;
    }
};

const Json* field(const Json& value,const char* key) {
    if(!value.is<Object>())return nullptr;
    const auto& object=value.as<Object>();
    const auto it=object.find(key);
    return it==object.end()?nullptr:&it->second;
}

bool notification_is(const Json& notification,const char* method,std::int64_t version) {
    const auto* name=field(notification,"method");
    const auto* params=field(notification,"params");
    if(!name || !name->is<std::string>() || name->as<std::string>()!=method || !params)return false;
    const auto* document=field(*params,"textDocument");
    const auto* number=document?field(*document,"version"):nullptr;
    if(!number)return false;
    if(number->is<std::int64_t>())return number->as<std::int64_t>()==version;
    return version>=0 && number->is<std::uint64_t>() && number->as<std::uint64_t>()==static_cast<std::uint64_t>(version);
}
}

int main() {
    using namespace cx::gpui;
    View<WorkspaceDemo> view(std::in_place);
    auto& model=view.model();
    if(!model.first || !model.second || !model.session_open || model.notifications.size()!=1 ||
       !notification_is(model.notifications[0],"textDocument/didOpen",1))return 1;
    bool edited=false;
    bool published=false;
    view.update([&](WorkspaceDemo& state,Context<WorkspaceDemo>& cx) {
        const auto* document=state.workspace.document(state.first);
        if(!document)return;
        const std::array<SourceEdit,1> edits{{{document->text().size(),document->text().size()," // pending edit"}}};
        auto result=state.workspace.apply_edits(state.first,document->version(),edits);
        edited=result && result->changed;
        if(edited && state.session.change(state.first)) {
            published=state.session.publish(state.diagnostics,example_publication(2)).has_value();
        }
        (void)state.search.refresh();
        state.refresh_outline();
        cx.notify();
    });
    if(!edited || !published || model.notifications.size()!=2 ||
       !notification_is(model.notifications[1],"textDocument/didChange",2))return 1;
    Scene scene;
    std::string error;
    auto draw=[&] {
        scene.clear();
        return view.draw(scene,{0,0,650,360},error);
    };
    if(!draw())return 1;
    if(!view.dispatch_action(Action::of(ChooseDocument{model.second})).handled || !draw())return 1;
    bool activated=false;
    view.update([&](WorkspaceDemo& state,Context<WorkspaceDemo>& cx) {
        const auto& visible=state.diagnostics_element.snapshot().visible;
        if(!visible.empty()) {
            const auto action=state.diagnostics_element.row_action(visible.front());
            activated=action && state.diagnostics_element.activate(*action);
        }
        cx.notify();
    });
    if(!activated || !model.navigation || model.navigation->document!=model.first ||
       model.navigation->version!=model.workspace.document(model.first)->version() ||
       model.navigation->begin!=17 || model.navigation->end!=18 || model.tabs.active()!=model.first)return 1;
    if(!view.dispatch_action(Action::of(ChooseDocument{model.first})).handled || !draw())return 1;
    if(!view.dispatch_action(Action::of(CloseDocument{})).handled || !draw())return 1;
    if(!view.push_focus_scope({"workspace/keep","workspace/discard"},"workspace/keep"))return 1;
    if(!view.dispatch_action(Action::of(ResolveClose{DocumentCloseDecision::cancel})).handled)return 1;
    (void)view.pop_focus_scope();
    if(!draw() || model.notifications.size()!=2 || !model.workspace.active_document())return 1;
    std::cout << "Open documents: " << model.tabs.tabs().size() << "\n";
    std::cout << "Active source: " << model.workspace.active_document()->text() << "\n";
    std::cout << "Diagnostic byte range: [" << model.navigation->begin << ", " << model.navigation->end << ")\n";
}
