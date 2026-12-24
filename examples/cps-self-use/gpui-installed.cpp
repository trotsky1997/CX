#include <cx/gpui.hpp>

#include <cstddef>
#include <cstdlib>
#include <optional>
#include <span>
#include <string>

namespace {

using namespace cx::gpui;

// Keep the example's checks and their side effects enabled in release builds.
void check(bool condition) {
    if (!condition) std::abort();
}

DocumentId open_buffer(DocumentWorkspace& workspace, std::string title, std::string text) {
    const auto result = workspace.open(std::move(title), std::move(text));
    check(result.has_value());
    return *result;
}

} // namespace

int main() {
    using namespace cx::gpui;

    DocumentWorkspace workspace;
    DocumentTabsState tabs(workspace);
    const auto first = open_buffer(workspace, "First", "alpha\n");
    const auto second = open_buffer(workspace, "Second", "beta\n");
    check(first != second);

    const auto* original = workspace.document(first);
    check(original != nullptr);
    const auto version = original->version();
    std::size_t notifications = 0;
    auto subscription = workspace.subscribe([&](const DocumentWorkspaceSnapshot&) {
        ++notifications;
    });
    const auto revision = workspace.state().get().revision;

    check(tabs.select(first).has_value());
    check(tabs.active() == first && workspace.active() == first);
    check(tabs.move_before(second, first).has_value());
    check(tabs.tabs().size() == 2);
    check(tabs.tabs()[0].id == second && tabs.tabs()[1].id == first);
    check(tabs.active() == first);
    check(tabs.rename(first, "Renamed").has_value());
    check(tabs.tabs()[1].title == "Renamed");
    check(workspace.document(first) == original && original->version() == version);
    check(notifications >= 2 && tabs.snapshot().revision > revision);

    const auto before_edit = notifications;
    const SourceEdit edit{0, 5, "ALPHA"};
    const auto result = workspace.apply_edits(first, version, std::span<const SourceEdit>(&edit, 1));
    check(result.has_value() && result->changed);
    check(workspace.document(first)->text() == "ALPHA\n");
    check(workspace.dirty(first) && tabs.tabs()[1].dirty);
    check(!workspace.dirty(second));
    check(notifications > before_edit);
    check(workspace.document(first) == original);
    check(tabs.active() == first && tabs.tabs()[1].id == first);
    DocumentDiagnostics panel(workspace);
    const auto publication=cx::json::parse(R"json({"uri":"file:///example.cpp","version":7,
        "diagnostics":[{"range":{"start":{"line":0,"character":0},"end":{"line":0,"character":5}},
        "severity":2,"code":"CX.example","message":"Current source"}]})json");
    check(publication.has_value());
    check(project_publish_diagnostics(workspace,panel,first,"file:///example.cpp",
        workspace.document(first)->version(),7,*publication).has_value());
    std::optional<DiagnosticNavigationTarget> navigated;
    DocumentDiagnosticsElement element(panel,[&](const auto& target){navigated=target;});
    const auto root=element.render();
    check(root.child_elements().size()==1);
    check(element.row_action(1).has_value() && element.activate(*element.row_action(1)));
    check(navigated && navigated->document==first && navigated->begin==0 && navigated->end==5);
    return 0;
}
