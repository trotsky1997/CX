#include "application.hpp"
#include "cx/gpui/text_field_element.hpp"

#include <string>

namespace gpui_declarative_demo {
struct TextFieldDemo {
    cx::gpui::TextFieldElement field{1, "Type here"};

    cx::gpui::Element render(cx::gpui::Context<TextFieldDemo>& context) {
        using namespace cx::gpui;
        auto root = div();
        root.style([](auto& style) {
            style.width = Length::percent(100);
            style.height = Length::percent(100);
            style.padding = Insets{24, 24, 24, 24};
            style.axis = Axis::vertical;
            style.gap = 10;
        });
        root.child(text("Name"));
        root.child(field.render(context, "name-field"));
        return root;
    }
};

int run_text_field() {
    return run_view<TextFieldDemo>();
}
} // namespace gpui_declarative_demo
