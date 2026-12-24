#include "cx/gpui/text_field_element.hpp"
#include "cx/gpui/view_context.hpp"

#include <cassert>
#include <string>

namespace {
struct FieldView {
    cx::gpui::TextFieldElement field{41, "hi"};
    std::string edited;

    cx::gpui::Element render(cx::gpui::Context<FieldView>& context) {
        using namespace cx::gpui;
        return div().style([](auto& style) { style.width = Length::px(240); style.height = Length::px(48); })
            .child(field.render(context, "query", [](FieldView& model, const std::string& value) {
                model.edited = value;
            }));
    }
};
}

int main() {
    using namespace cx::gpui;
    View<FieldView> view(std::in_place);
    Scene scene;
    std::string error;
    assert(view.draw(scene, {0, 0, 240, 48}, error));
    assert(view.tree() && view.tree()->bounds("query"));
    assert(view.focus("query"));
    const auto typed = view.dispatch(TextEvent{"!"});
    assert(typed.handled || view.model().field.text() == "hi!");
    assert(view.model().field.text() == "hi!");
    assert(view.model().edited == "hi!");
    assert(view.draw(scene, {0, 0, 240, 48}, error));
    assert(!scene.commands().empty());
}
