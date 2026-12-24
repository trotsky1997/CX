#include "cx/gpui/document_diagnostics_element.hpp"

#include <array>
#include <stdexcept>
#include <string>
#include <map>
#include <vector>

namespace {
using namespace cx::gpui;

void require(bool condition) {
    if (!condition) throw std::runtime_error("document diagnostics element test failed");
}

void diagnostics_element_rows_and_actions() {
    DocumentWorkspace workspace;
    DocumentId document{};
    std::uint64_t version{};
    auto workspace_subscription = workspace.subscribe([&](const DocumentWorkspaceSnapshot& snapshot) {
        for (const auto& item : snapshot.documents) {
            if (item.id == snapshot.active) { document = item.id; version = item.version; }
        }
    });
    const auto opened = workspace.open("example", "abcdef");
    require(opened.has_value() && document == *opened);
    DocumentDiagnostics diagnostics(workspace);
    const std::array records{
        DocumentDiagnosticRecord{11, DiagnosticSeverity::error, "E1", 0, 2, "Missing value"},
        DocumentDiagnosticRecord{22, DiagnosticSeverity::warning, "W1", 3, 5, "Unused value"}
    };
    require(diagnostics.replace(document, version, records).has_value());
    std::vector<DiagnosticNavigationTarget> navigations;
    DocumentDiagnosticsElement control(diagnostics,
        [&](const DiagnosticNavigationTarget& target) { navigations.push_back(target); });
    const auto scene = control.render();
    require(scene.child_elements().size() == 2);
    require(scene.child_elements()[0].id() == document_diagnostics_row_id("document-diagnostics", document, version, 11));
    require(scene.child_elements()[0].child_elements()[0].text_value() == "Error E1: Missing value");
    ElementTree tree(scene);
    tree.arrange({0, 0, 640, 200});
    Scene painted;
    std::string paint_error;
    require(tree.paint(painted, paint_error) && painted.complete());
    require(tree.focus("document-diagnostics"));
    require(tree.dispatch(KeyEvent{Key::down, true}).handled);
    require(control.snapshot().selection == 11);
    require(tree.dispatch(KeyEvent{Key::enter, true}).handled);
    require(navigations.size() == 1 && navigations.back().begin == 0);
    navigations.clear();
    std::map<std::string, std::uint64_t> identities;
    const auto ids = [&](std::string_view key) {
        return identities.try_emplace(std::string(key), identities.size() + 1).first->second;
    };
    const auto rebuilt = control.render();
    ElementTree accessible_tree(rebuilt);
    accessible_tree.arrange({0,0,640,200});
    auto accessibility = build_element_accessibility(rebuilt, accessible_tree,
        [&](const Element& element) { return control.accessibility_metadata(element, ids); });
    auto factory = control.accessibility_actions(ids);
    auto second_node = ids(document_diagnostics_row_id("document-diagnostics", document, version, 22));
    require(accessibility.tree.find(second_node)->role == AccessibilityRole::Button);
    require(std::holds_alternative<std::monostate>(dispatch_element_accessibility_action(
        accessible_tree, accessibility, AccessibilityActivate{second_node}, factory)));
    require(navigations.size() == 1 && navigations.back().begin == 3);
    navigations.clear();
    const auto first = control.row_action(11);
    const auto second = control.row_action(22);
    require(first.has_value() && second.has_value());
    require(control.activate(*first));
    require(navigations.size() == 1 && navigations.back().document == document &&
            navigations.back().version == version && navigations.back().begin == 0 && navigations.back().end == 2);
    require(control.move_selection(1));
    require(control.activate_selection());
    require(navigations.size() == 2 && navigations.back().begin == 3);

    const auto before_filter = control.row_action(11);
    require(before_filter.has_value());
    diagnostics.set_filter({DiagnosticSeverity::warning, {}});
    require(control.render().child_elements().size() == 1);
    require(!control.activate(*before_filter));
    require(!control.row_action(11));
    require(navigations.size() == 2);

    const auto before_replace = control.row_action(22);
    require(before_replace.has_value());
    auto replacement = records;
    replacement[1].begin = 4;
    replacement[1].end = 6;
    require(diagnostics.replace(document, version, replacement).has_value());
    require(!control.activate(*before_replace));
    const auto current = control.row_action(22);
    require(current.has_value() && control.activate(*current));
    require(navigations.size() == 3 && navigations.back().begin == 4 && navigations.back().end == 6);
    require(workspace.close(document).has_value());
    require(!control.activate(*current));
    require(control.render().child_elements().empty());
}
}

int main() {
    diagnostics_element_rows_and_actions();
}
