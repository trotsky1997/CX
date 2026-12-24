#pragma once

#include "../../support/cx/gpui/combo_box_element.hpp"

namespace gpui_combo_box_demo {
using namespace cx::gpui;

inline std::shared_ptr<ComboBoxState> make_choices() {
    return std::make_shared<ComboBoxState>(9201,std::vector<ComboBoxItem>{
        {1,"Amber","amber"},
        {2,"Azure","azure"},
        {3,"Graphite","graphite"},
        {4,"Unavailable theme","unavailable",false}
    },4);
}

inline ComboBoxView make_view(std::shared_ptr<ComboBoxState> state) {
    ComboBoxStyle options;
    options.label="Theme";
    options.placeholder="Choose a theme";
    return ComboBoxView("theme",std::move(state),std::move(options));
}
}
