// SPDX-License-Identifier: Apache-2.0
#include "cxdbg_gpui_material_view.hpp"
#include <cassert>

int main() {
    using namespace cx::debug;
    using namespace cx::debug::gpui_material_view;
    DebugMaterials data; data.status = "parsed"; data.format = "synthetic"; data.address_kind = "file offset";
    data.lines = {{0x10, 4, "src/alpha.cpp", "alpha", 12, {}}, {0x20, 8, "src/beta.cpp", "beta", 27, 3}, {0x30, 2, "src/alpha.cpp", "alpha", 31, {}}};
    Model model(data);
    assert(model.rows().size() == 3 && model.visible_count() == 3);
    model.set_filter("beta"); assert(model.visible_count() == 1);
    model.select_visible(0); assert(model.selected_index() && *model.selected_index() == 1);
    model.scroll(20); assert(model.first_visible() == 0);
    model.set_filter("src/alpha.cpp"); assert(model.visible_count() == 2);
    model.select_visible(1); assert(model.selected_index() && *model.selected_index() == 2);
    model.set_filter("missing"); assert(model.visible_count() == 0);
    cx::gpui::Scene scene; model.render(scene, {800, 480}); assert(scene.complete());
    return 0;
}
