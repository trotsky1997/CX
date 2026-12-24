#include "cx/gpui/element_accessibility.hpp"

#include <cassert>
#include <optional>
#include <string>
#include <variant>

using namespace cx::gpui;

int main() {
    int clicks = 0;
    auto button = div();
    button.id("save").on_click([&](const ClickEvent&, EventContext&) { ++clicks; });
    auto caption = text("Save");
    caption.id("caption");
    button.child(std::move(caption));

    auto panel = div();
    panel.id("panel").child(std::move(button));
    auto root = div();
    root.id("window").child(std::move(panel));
    const Element description = root;
    ElementTree elements(std::move(root));
    elements.arrange({0, 0, 320, 200});

    const ElementAccessibilityMetadataLookup metadata = [](const Element& element)
        -> std::optional<ElementAccessibilityMetadata> {
        ElementAccessibilityMetadata info;
        if (element.id() == "window") info.id = 1;
        else if (element.id() == "panel") {
            info.id = 2;
            info.role = AccessibilityRole::Group;
        } else if (element.id() == "save") {
            info.id = 3;
            info.role = AccessibilityRole::Button;
            info.label = "Save document";
            info.focusable = true;
        } else if (element.id() == "caption") info.id = 4;
        else return std::nullopt;
        return info;
    };

    auto snapshot = build_element_accessibility(description, elements, metadata);
    assert(snapshot.tree.size() == 4);
    assert(snapshot.tree.root()->role == AccessibilityRole::Window);
    assert(snapshot.tree.children(1).at(0)->id == 2);
    assert(snapshot.tree.children(2).at(0)->id == 3);
    assert(snapshot.tree.children(3).at(0)->id == 4);
    assert(snapshot.tree.find(4)->label == "Save");
    assert(snapshot.tree.find(3)->label == "Save document");
    assert(snapshot.tree.find(3)->bounds.width == elements.bounds("save")->width);
    assert(!snapshot.tree.focused());

    const auto focus = dispatch_element_accessibility_action(elements, snapshot, AccessibilityFocus{3});
    assert(std::holds_alternative<std::monostate>(focus));
    snapshot = build_element_accessibility(description, elements, metadata);
    assert(snapshot.tree.focused() && snapshot.tree.focused()->id == 3);
    const auto activation = dispatch_element_accessibility_action(elements, snapshot, AccessibilityActivate{3});
    assert(std::holds_alternative<std::monostate>(activation));
    assert(clicks == 1);
    const auto invalid = dispatch_element_accessibility_action(elements, snapshot, AccessibilityActivate{4});
    assert(std::get<AccessibilityActionError>(invalid).code == AccessibilityActionErrorCode::UnsupportedRole);
}
