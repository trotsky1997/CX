// SPDX-License-Identifier: Apache-2.0
#include "cxdbg_gpui_material_view.hpp"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <set>
#include <string>

namespace cx::debug::gpui_material_view {
namespace {
std::string lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) { return static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c); });
    return value;
}
}

Model::Model(const DebugMaterials& materials)
    : format_(materials.format), address_kind_(materials.address_kind), status_(materials.status) {
    rows_.reserve(materials.lines.size());
    for (const auto& line : materials.lines)
        rows_.push_back({line.offset, line.length, line.source, line.unit, line.line, line.column});
}
void Model::set_filter(std::string value) { filter_ = std::move(value); first_ = 0; has_selection_ = false; }
bool Model::matches(const Row& row) const {
    if (filter_.empty()) return true;
    const auto needle = lower(filter_);
    return lower(row.source).find(needle) != std::string::npos ||
           lower(row.unit).find(needle) != std::string::npos ||
           std::to_string(row.line).find(needle) != std::string::npos;
}
std::vector<std::size_t> Model::filtered_indices() const {
    std::vector<std::size_t> result;
    for (std::size_t i = 0; i < rows_.size(); ++i) if (matches(rows_[i])) result.push_back(i);
    return result;
}
std::size_t Model::visible_count() const {
    std::size_t count = 0;
    for (const auto& row : rows_) if (matches(row)) ++count;
    return count;
}
void Model::scroll(int amount) {
    const auto count = visible_count();
    const auto maximum = count > 8 ? count - 8 : 0;
    if (amount < 0) first_ -= std::min(first_, static_cast<std::size_t>(-static_cast<long long>(amount)));
    else first_ = std::min(maximum, first_ + static_cast<std::size_t>(amount));
}
void Model::select_visible(std::size_t row) {
    const auto indices = filtered_indices();
    if (first_ + row < indices.size() && row < 8) { selected_ = indices[first_ + row]; has_selection_ = true; }
}
void Model::render(cx::gpui::Scene& scene, cx::gpui::Size size) const {
    (void)paint(scene, {0, 0, size.width, size.height});
}
bool Model::paint(cx::gpui::Scene& scene, cx::gpui::Rect bounds, bool command_hint) const {
    using namespace cx::gpui;
    const Size size{bounds.width, bounds.height};
    const auto rect = [&](Rect value, Color color, float radius) {
        value.x += bounds.x; value.y += bounds.y; return scene.rect({value, color, radius});
    };
    const auto text = [&](Point position, std::string value, Color color, float font_size) {
        position.x += bounds.x; position.y += bounds.y; return scene.text({position, std::move(value), color, font_size});
    };
    const Color ink{31, 42, 56, 255}, muted{102, 114, 130, 255}, accent{38, 93, 145, 255};
    if (!rect({0, 0, size.width, size.height}, {246, 248, 251, 255}, 0) ||
        !text({20, 20}, "CXDBG  /  Debug materials", ink, 22) ||
        !text({20, 52}, "Filter: " + (filter_.empty() ? std::string("(type to filter recorded path, unit, or line)") : filter_), accent, 14) ||
        !text({20, 77}, "Status: " + status_ + "    Format: " + format_ + "    Address kind: " + address_kind_, muted, 12) ||
        !text({20, 101}, "Recorded source                         Line       Offset       Length       Unit", muted, 12)) return false;
    const auto indices = filtered_indices();
    const auto end = std::min(indices.size(), first_ + 8);
    float y = 126;
    for (std::size_t n = first_; n < end; ++n, y += 31) {
        const auto& r = rows_[indices[n]];
        if (has_selection_ && selected_ == indices[n] && !rect({12, y - 5, std::max(0.0f, size.width - 24), 27}, {222, 235, 247, 255}, 4)) return false;
        auto source = r.source;
        if (source.size() > 40) source = "..." + source.substr(source.size() - 37);
        if (!text({20, y}, source, ink, 13) ||
            !text({size.width * .57F, y}, std::to_string(r.line) + (r.column ? ":" + std::to_string(*r.column) : ""), ink, 13) ||
            !text({size.width * .68F, y}, "0x" + [&] { char b[32]; std::snprintf(b, sizeof b, "%llx", static_cast<unsigned long long>(r.offset)); return std::string(b); }(), ink, 13) ||
            !text({size.width * .82F, y}, std::to_string(r.length), ink, 13) ||
            !text({size.width * .91F, y}, r.unit, muted, 11)) return false;
    }
    return text({20, size.height - 25}, command_hint ? "Wheel: scroll  Click: select  Type: filter  Esc: clear  Ctrl+Enter: commands" :
        "Wheel: scroll   Click: select   Type: filter   Backspace: edit   Esc: clear", muted, 12);
}

bool apply_material_action(Model& model, const cx::gpui::Action& action) {
    if (action.name == ClearFilter::action_name && action.get<ClearFilter>()) { model.set_filter(""); return true; }
    if (action.name == ScrollRows::action_name) {
        if (const auto* value = action.get<ScrollRows>()) { model.scroll(value->amount); return true; }
    } else if (action.name == SelectVisibleRow::action_name) {
        if (const auto* value = action.get<SelectVisibleRow>()) { model.select_visible(value->row); return true; }
    } else if (action.name == FilterRecordedSource::action_name) {
        if (const auto* value = action.get<FilterRecordedSource>()) { model.set_filter(value->source); return true; }
    }
    return false;
}
std::vector<cx::gpui::PaletteCommand> material_commands(const Model& model) {
    using namespace cx::gpui;
    const auto count = model.visible_count();
    std::vector<PaletteCommand> result{
        {"clear-filter", "Clear material filter", Action::of(ClearFilter{}), "Ctrl+Backspace", "Materials", !model.filter().empty()},
        {"next-page", "Next eight material rows", Action::of(ScrollRows{8}), "Alt+Down", "Materials", count > 8 && model.first_visible() < count - 8},
        {"previous-page", "Previous eight material rows", Action::of(ScrollRows{-8}), "Alt+Up", "Materials", model.first_visible() > 0},
        {"select-first", "Select first visible material row", Action::of(SelectVisibleRow{}), "Alt+Home", "Materials", count > 0}};
    std::set<std::string> sources;
    for (const auto& row : model.rows()) {
        if (row.source.empty() || !sources.insert(row.source).second) continue;
        if (result.size() == 128) break;
        result.emplace_back("filter-source/" + std::to_string(sources.size()), "Filter source: " + row.source,
            Action::of(FilterRecordedSource{row.source}), "", "Recorded source", model.filter() != row.source);
    }
    return result;
}
Viewer::Viewer(const DebugMaterials& materials)
    : materials_(std::make_shared<Model>(materials)), surface_(std::make_shared<cx::gpui::Rect>()), palette_(1, material_commands(*materials_)) {}
std::vector<cx::gpui::KeyBinding> material_key_bindings() {
    using namespace cx::gpui;
    return {{"ctrl-enter", Action::of(ToggleCommands{}), "debug-materials", false},
            {"ctrl-backspace", Action::of(ClearFilter{}), "materials"},
            {"alt-down", Action::of(ScrollRows{8}), "materials"},
            {"alt-up", Action::of(ScrollRows{-8}), "materials"},
            {"alt-home", Action::of(SelectVisibleRow{}), "materials"}};
}
void Viewer::refresh_commands() { (void)palette_.replace_commands(material_commands(*materials_)); }
void Viewer::input(const cx::gpui::InputEvent& event, cx::gpui::Context<Viewer>& context) {
    using namespace cx::gpui;
    bool changed = false;
    if (const auto* text = std::get_if<TextEvent>(&event); text && !text->utf8.empty()) {
        materials_->set_filter(materials_->filter() + text->utf8); changed = true;
    } else if (const auto* key = std::get_if<KeyEvent>(&event); key && key->pressed && key->modifiers == 0) {
        if (key->key == Key::escape) { materials_->set_filter(""); changed = true; }
        else if (key->key == Key::backspace && !materials_->filter().empty()) {
            auto filter = materials_->filter(); auto at = filter.size() - 1;
            while (at && (static_cast<unsigned char>(filter[at]) & 0xc0) == 0x80) --at;
            filter.erase(at); materials_->set_filter(std::move(filter)); changed = true;
        }
    } else if (const auto* pointer = std::get_if<PointerEvent>(&event)) {
        if (pointer->kind == PointerEvent::Kind::wheel && pointer->wheel_y) { materials_->scroll(pointer->wheel_y > 0 ? -3 : 3); changed = true; }
        else if (pointer->kind == PointerEvent::Kind::down && pointer->button == MouseButton::left &&
                 pointer->position.y >= surface_->y + 121 && pointer->position.y < surface_->y + 369) {
            materials_->select_visible(static_cast<std::size_t>((pointer->position.y - surface_->y - 121) / 31)); changed = true;
        }
    }
    if (changed) { refresh_commands(); context.notify(); context.stop_propagation(); }
}
cx::gpui::Element Viewer::render(cx::gpui::Context<Viewer>& context) {
    using namespace cx::gpui;
    auto root = div(); root.id("material-viewer").size_full().flex_col().key_context("debug-materials");
    const auto apply = context.listener([](Viewer& self, const Action& action, Context<Viewer>& ctx) {
        if (apply_material_action(*self.materials_, action)) { self.refresh_commands(); ctx.notify(); }
        else ctx.propagate();
    });
    for (const auto name : {ClearFilter::action_name, ScrollRows::action_name, SelectVisibleRow::action_name, FilterRecordedSource::action_name})
        root.on_action(std::string(name), apply);
    root.on_action<ToggleCommands>(context.listener([](Viewer& self, const ToggleCommands&, Context<Viewer>& ctx) {
        if (self.palette_.is_open()) self.palette_.close(ctx); else self.palette_.open(ctx, "material-commands", "materials");
    }));
    root.capture_input(context.listener([](Viewer& self, const InputEvent& event, Context<Viewer>& ctx) {
        (void)self.palette_.observe_outside(ctx,event);
        if (const auto* key = std::get_if<KeyEvent>(&event); key && key->pressed && key->key == Key::escape && !key->modifiers && self.palette_.is_open()) {
            self.palette_.close(ctx); ctx.stop_propagation(); ctx.prevent_default();
        }
    }));
    auto surface = Element::custom([](Size available) { return Size{available.width, 0}; },
        [model = materials_, bounds = surface_](Scene& scene, Rect area) { *bounds = area; return model->paint(scene, area, true); });
    surface.id("materials").focusable().key_context("materials").w_full().grow().min_size({0, 100});
    surface.on_input(context.listener([](Viewer& self, const InputEvent& event, Context<Viewer>& ctx) { self.input(event, ctx); }));
    root.child(std::move(surface)); root.child(palette_.render(context, "material-commands"));
    return root;
}
} // namespace cx::debug::gpui_material_view
