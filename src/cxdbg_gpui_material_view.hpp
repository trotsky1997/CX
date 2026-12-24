// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cxdbg_materials.hpp"
#include "cx/gpui/scene.hpp"
#include "cx/gpui/command_palette_element.hpp"
#include <cstddef>
#include <string>
#include <vector>

namespace cx::debug::gpui_material_view {
struct Row {
    std::uint64_t offset{}, length{};
    std::string source, unit;
    std::uint32_t line{};
    std::optional<std::uint32_t> column;
};

class Model {
public:
    explicit Model(const DebugMaterials& materials);
    void set_filter(std::string filter);
    const std::string& filter() const noexcept { return filter_; }
    void scroll(int rows);
    void select_visible(std::size_t row);
    std::size_t visible_count() const;
    std::size_t first_visible() const noexcept { return first_; }
    std::optional<std::size_t> selected_index() const noexcept { return has_selection_ ? std::optional<std::size_t>(selected_) : std::nullopt; }
    const std::vector<Row>& rows() const noexcept { return rows_; }
    void render(cx::gpui::Scene& scene, cx::gpui::Size size) const;
    bool paint(cx::gpui::Scene&, cx::gpui::Rect bounds, bool command_hint = false) const;
private:
    std::vector<Row> rows_;
    std::string format_, address_kind_, status_, filter_;
    std::size_t first_{}, selected_{};
    bool has_selection_{};
    bool matches(const Row&) const;
    std::vector<std::size_t> filtered_indices() const;
};

struct ClearFilter { static constexpr std::string_view action_name = "cxdbg.materials.clear-filter"; };
struct ScrollRows { static constexpr std::string_view action_name = "cxdbg.materials.scroll"; int amount; };
struct SelectVisibleRow { static constexpr std::string_view action_name = "cxdbg.materials.select"; std::size_t row = 0; };
struct FilterRecordedSource { static constexpr std::string_view action_name = "cxdbg.materials.filter-source"; std::string source; };
struct ToggleCommands { static constexpr std::string_view action_name = "cxdbg.materials.commands"; };

// All actions operate on already loaded rows. Recorded paths are filter data;
// this dispatcher never opens a path, launches a program or accesses a process.
bool apply_material_action(Model&, const cx::gpui::Action&);
std::vector<cx::gpui::PaletteCommand> material_commands(const Model&);
std::vector<cx::gpui::KeyBinding> material_key_bindings();

class Viewer {
public:
    explicit Viewer(const DebugMaterials&);
    const Model& materials() const noexcept { return *materials_; }
    const cx::gpui::CommandPaletteElement& palette() const noexcept { return palette_; }
    void set_dispatch(cx::gpui::CommandPaletteState::Dispatch dispatch) { palette_.set_dispatch(std::move(dispatch)); }
    cx::gpui::Element render(cx::gpui::Context<Viewer>&);
private:
    void refresh_commands();
    void input(const cx::gpui::InputEvent&, cx::gpui::Context<Viewer>&);
    std::shared_ptr<Model> materials_;
    std::shared_ptr<cx::gpui::Rect> surface_;
    cx::gpui::CommandPaletteElement palette_;
};
} // namespace cx::debug::gpui_material_view
