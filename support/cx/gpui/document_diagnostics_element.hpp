#pragma once

#include "document_diagnostics.hpp"
#include "view_context.hpp"

#include <algorithm>
#include <cstdint>
#include <functional>
#include <iterator>
#include <vector>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace cx::gpui {

struct DocumentDiagnosticsRowAction {
    static constexpr std::string_view action_name = "gpui.document-diagnostics.activate";
    DocumentId document{};
    std::uint64_t version{};
    DiagnosticId id{};
    std::uint64_t revision{};
};

[[nodiscard]] inline std::string document_diagnostics_row_id(
    std::string_view key, DocumentId document, std::uint64_t version, DiagnosticId id) {
    return std::string(key) + "/document/" + std::to_string(document) +
        "/version/" + std::to_string(version) + "/diagnostic/" + std::to_string(id);
}

[[nodiscard]] inline std::string_view diagnostic_severity_name(DiagnosticSeverity severity) {
    switch (severity) {
    case DiagnosticSeverity::error: return "Error";
    case DiagnosticSeverity::warning: return "Warning";
    case DiagnosticSeverity::info: return "Info";
    }
    return "Unknown";
}

struct DocumentDiagnosticsElementStyle {
    Color background{rgb(0x20242c)};
    Color selected{rgb(0x3b4659)};
    Color foreground{rgb(0xf1f3f6)};
    Color error{rgb(0xff7777)};
    Color warning{rgb(0xf4c66a)};
    Color info{rgb(0x79aaff)};
    float font_size{14};
    float row_height{28};
};

// UI-thread control. The model must outlive the control and its rendered trees.
// The control retains only the projection and obtains records from the model.
class DocumentDiagnosticsElement {
public:
    using Navigate = std::function<void(const DiagnosticNavigationTarget&)>;

    DocumentDiagnosticsElement(DocumentDiagnostics& model, Navigate navigate, std::string key = "document-diagnostics",
                               DocumentDiagnosticsElementStyle style = {})
        : model_(model), snapshot_(model.state().get()), navigate_(std::move(navigate)),
          key_(std::move(key)), style_(style),
          subscription_(model_.subscribe([this](const DocumentDiagnosticsSnapshot& next) {
              snapshot_ = next;
              ++notifications_;
              const auto repaint = repaint_;
              if (repaint) repaint();
          })) {}

    DocumentDiagnosticsElement(const DocumentDiagnosticsElement&) = delete;
    DocumentDiagnosticsElement& operator=(const DocumentDiagnosticsElement&) = delete;
    DocumentDiagnosticsElement(DocumentDiagnosticsElement&&) = delete;
    DocumentDiagnosticsElement& operator=(DocumentDiagnosticsElement&&) = delete;

    void on_repaint(std::function<void()> repaint) { repaint_ = std::move(repaint); }
    [[nodiscard]] const DocumentDiagnosticsSnapshot& snapshot() const noexcept { return snapshot_; }

    [[nodiscard]] std::optional<DocumentDiagnosticsRowAction> row_action(DiagnosticId id) const {
        if (snapshot_.status != DocumentDiagnosticsStatus::current ||
            model_.status() != DocumentDiagnosticsStatus::current ||
            snapshot_.document != model_.document_id() ||
            snapshot_.version != model_.source_version() ||
            std::find(snapshot_.visible.begin(), snapshot_.visible.end(), id) == snapshot_.visible.end() ||
            !model_.record(id)) return std::nullopt;
        return DocumentDiagnosticsRowAction{snapshot_.document, snapshot_.version, id, snapshot_.revision};
    }

    // Validate against the live projection before selecting or navigating. The
    // revision also rejects a replacement that reuses the same document/version/ID.
    bool activate(const DocumentDiagnosticsRowAction& action) {
        const auto current = row_action(action.id);
        if (!current || current->document != action.document || current->version != action.version ||
            current->revision != action.revision) return false;
        if (snapshot_.selection != action.id) {
            const auto before = notifications_;
            if (!model_.select(action.id)) return false;
            // A subscriber may replace or filter the set during selection.
            if (notifications_ != before + 1) return false;
        }
        const auto after = row_action(action.id);
        if (!after || after->document != action.document || after->version != action.version ||
            snapshot_.selection != action.id) return false;
        const auto target = model_.target(action.id);
        if (!target) return false;
        const auto navigate = navigate_;
        if (navigate) navigate(*target);
        return true;
    }

    bool move_selection(int direction) {
        if (!direction || snapshot_.status != DocumentDiagnosticsStatus::current || snapshot_.visible.empty())
            return false;
        const auto& ids = snapshot_.visible;
        auto it = snapshot_.selection ? std::find(ids.begin(), ids.end(), *snapshot_.selection) : ids.end();
        DiagnosticId id{};
        if (it == ids.end()) id = direction > 0 ? ids.front() : ids.back();
        if (it != ids.end()) {
            if (direction > 0) {
                const auto next = std::next(it);
                id = next == ids.end() ? *it : *next;
            } else id = it == ids.begin() ? *it : *std::prev(it);
        }
        return row_action(id).has_value() && model_.select(id);
    }

    bool activate_selection() {
        if (!snapshot_.selection) return false;
        const auto action = row_action(*snapshot_.selection);
        return action && activate(*action);
    }

    [[nodiscard]] Element render() {
        auto root = div();
        root.id(key_).flex_col().gap(2).bg(style_.background).focusable()
            .on_action<DocumentDiagnosticsRowAction>([this](const auto& action, EventContext& context) {
                if (!activate(action)) context.propagate();
            })
            .on_input([this](const InputEvent& input, EventContext& context) {
                const auto* key = std::get_if<KeyEvent>(&input);
                if (!key || !key->pressed || key->modifiers != 0) return;
                if ((key->key == Key::up && move_selection(-1)) ||
                    (key->key == Key::down && move_selection(1)) ||
                    (key->key == Key::enter && !key->repeat && activate_selection())) {
                    context.prevent_default();
                    context.stop_propagation();
                }
            });
        for (const auto id : snapshot_.visible) {
            const auto action = row_action(id);
            const auto* record = model_.record(id);
            if (!action || !record) continue;
            const auto severity = diagnostic_severity_name(record->severity);
            std::string label(severity);
            if (!record->code.empty()) label += " " + record->code;
            label += ": " + record->message;
            const auto color = record->severity == DiagnosticSeverity::error ? style_.error :
                record->severity == DiagnosticSeverity::warning ? style_.warning : style_.info;
            const auto row_id = document_diagnostics_row_id(key_, action->document, action->version, id);
            auto row = div();
            row.id(row_id).flex_row().items_center().h(style_.row_height).px(8)
                .text_size(style_.font_size).focusable()
                .bg(snapshot_.selection == id ? style_.selected : style_.background)
                .on_click([this, action = *action](const ClickEvent& click, EventContext& context) {
                    if (click.button == MouseButton::left && activate(action)) context.stop_propagation();
                });
            auto caption = text(std::move(label));
            caption.id(row_id + "/label").text_color(color).text_size(style_.font_size);
            row.child(std::move(caption));
            root.child(std::move(row));
        }
        return root;
    }

    // Supply the host's stable numeric ID allocator when building an accessibility
    // snapshot. Text children carry the same severity/code/message as the row.
    [[nodiscard]] std::optional<ElementAccessibilityMetadata> accessibility_metadata(
        const Element& element, const std::function<std::uint64_t(std::string_view)>& id_for) const {
        if (!id_for || element.id().empty()) return std::nullopt;
        ElementAccessibilityMetadata info;
        info.id = id_for(element.id());
        if (element.id() == key_) {
            info.role = AccessibilityRole::Group;
            info.label = "Document diagnostics";
            info.focusable = true;
            return info;
        }
        for (const auto id : snapshot_.visible) {
            const auto row = document_diagnostics_row_id(key_, snapshot_.document, snapshot_.version, id);
            if (element.id() == row) {
                const auto* record = model_.record(id);
                if (!record) return std::nullopt;
                info.role = AccessibilityRole::Button;
                info.label = std::string(diagnostic_severity_name(record->severity));
                if (!record->code.empty()) info.label += " " + record->code;
                info.label += ": " + record->message;
                info.focusable = true;
                info.selected = snapshot_.selection == id;
                info.activate_action = DocumentDiagnosticsRowAction::action_name;
                return info;
            }
            if (element.id() == row + "/label") {
                info.role = AccessibilityRole::Label;
                info.label = element.text_value();
                return info;
            }
        }
        return std::nullopt;
    }

    [[nodiscard]] ElementAccessibilityActionFactory accessibility_actions(
        const std::function<std::uint64_t(std::string_view)>& id_for) const {
        std::vector<std::pair<std::uint64_t, DocumentDiagnosticsRowAction>> routes;
        if (id_for) for (const auto id : snapshot_.visible) {
            auto action = row_action(id);
            if (action) routes.emplace_back(id_for(document_diagnostics_row_id(
                key_, action->document, action->version, id)), *action);
        }
        return [routes = std::move(routes)](std::string_view name, const AccessibilityAction& action)
            -> std::optional<Action> {
            if (name != DocumentDiagnosticsRowAction::action_name) return std::nullopt;
            const auto* activate = std::get_if<AccessibilityActivate>(&action);
            if (!activate) return std::nullopt;
            for (const auto& [id, request] : routes)
                if (id == activate->node_id) return Action::of(request);
            return std::nullopt;
        };
    }

private:
    DocumentDiagnostics& model_;
    DocumentDiagnosticsSnapshot snapshot_;
    Navigate navigate_;
    std::string key_;
    DocumentDiagnosticsElementStyle style_;
    std::function<void()> repaint_;
    std::uint64_t notifications_{};
    Subscription subscription_;
};

} // namespace cx::gpui
