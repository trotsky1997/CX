// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cxdbg_gpui_material_view.hpp"
#include "cxdbg_gpui_session.hpp"
#include "cx/gpui/dock_workbench_element.hpp"
#include "cx/gpui/tree_table_element.hpp"
#include "cx/gpui/text_editor_element.hpp"
#include "cx/gpui/breadcrumb_element.hpp"
#include "cx/gpui/toast_element.hpp"
#include "cx/gpui/menu_bar_element.hpp"
#include "cx/gpui/text_find_element.hpp"
#include "cx/gpui/go_to_line_element.hpp"

#include <map>

namespace cx::debug::gpui_workbench {

struct ShowSource {
    static constexpr std::string_view action_name="cxdbg.workbench.show-source";
};
struct SelectLine {
    static constexpr std::string_view action_name="cxdbg.workbench.select-line";
    std::uint64_t id{};
};
struct CopyRecordedLine { static constexpr std::string_view action_name="cxdbg.workbench.copy-recorded-line"; };
struct CopyRecordedLocation { static constexpr std::string_view action_name="cxdbg.workbench.copy-recorded-location"; };
struct StartDebugSession { static constexpr std::string_view action_name="cxdbg.workbench.debug.start"; };
struct PauseDebugSession { static constexpr std::string_view action_name="cxdbg.workbench.debug.pause"; };
struct ContinueDebugSession { static constexpr std::string_view action_name="cxdbg.workbench.debug.continue"; };
struct StepDebugSession { static constexpr std::string_view action_name="cxdbg.workbench.debug.step"; };
struct StopDebugSession { static constexpr std::string_view action_name="cxdbg.workbench.debug.stop"; };
struct ContinueOrStartDebugSession { static constexpr std::string_view action_name="cxdbg.workbench.debug.continue-or-start"; };

class WorkbenchState : public std::enable_shared_from_this<WorkbenchState> {
public:
    [[nodiscard]] static std::shared_ptr<WorkbenchState> create(const DebugMaterials&,std::string key="cxdbg-workbench");
    [[nodiscard]] const DebugMaterials& materials() const noexcept { return materials_; }
    [[nodiscard]] const std::string& key() const noexcept { return key_; }
    [[nodiscard]] const std::shared_ptr<cx::gpui::DockWorkbenchState>& dock() const noexcept { return dock_; }
    [[nodiscard]] const std::shared_ptr<cx::gpui::TreeTableState>& sources() const noexcept { return sources_; }
    [[nodiscard]] const std::shared_ptr<cx::gpui::DataTableState>& lines() const noexcept { return lines_; }
    [[nodiscard]] const std::shared_ptr<cx::gpui::DataTableState>& properties() const noexcept { return properties_; }
    [[nodiscard]] const std::shared_ptr<cx::gpui::DataTableState>& issues() const noexcept { return issues_; }
    [[nodiscard]] const std::shared_ptr<cx::gpui::TextEditorState>& preview() const noexcept { return preview_; }
    [[nodiscard]] const std::shared_ptr<cx::gpui::TextEditorFindState>& source_find() const noexcept { return find_; }
    [[nodiscard]] std::string find_query_id() const { return cx::gpui::text_find_query_id(key_+"/source-editor/find"); }
    [[nodiscard]] const std::shared_ptr<cx::gpui::TextEditorGoToLineState>& source_navigation() const noexcept { return navigation_; }
    [[nodiscard]] std::string navigation_query_id() const { return cx::gpui::go_to_line_query_id(key_+"/source-editor/goto"); }
    [[nodiscard]] const std::shared_ptr<cx::gpui::BreadcrumbState>& location() const noexcept { return location_; }
    [[nodiscard]] const std::shared_ptr<cx::gpui::ToastQueue>& notifications() const noexcept { return notifications_; }
    [[nodiscard]] const std::shared_ptr<cx::gpui::MenuBarState>& menus() const noexcept { return menus_; }
    [[nodiscard]] cx::gpui::CommandPaletteElement& palette() noexcept { return palette_; }
    [[nodiscard]] const cx::gpui::CommandPaletteElement& palette() const noexcept { return palette_; }
    [[nodiscard]] std::optional<std::uint64_t> selected_id() const noexcept { return selected_; }
    [[nodiscard]] const MaterialLine* selected_line() const noexcept;
    [[nodiscard]] const std::string& source_filter() const noexcept { return source_filter_; }
    [[nodiscard]] bool has_source_filter() const noexcept { return source_filter_active_; }
    [[nodiscard]] bool source_list_truncated() const noexcept { return source_truncated_; }
    bool filter_source(std::string source,std::optional<std::string> unit={});
    void clear_filter();
    bool select_line(std::optional<std::uint64_t>);
    bool select_source_node(std::optional<cx::gpui::TreeNodeId>);
    // The host supplies owned text deliberately. Recorded paths never become
    // filesystem reads through this view.
    bool provide_source(std::string recorded_source,std::string text,std::string& error);
    bool show_source(std::string& error);
    void set_clipboard(cx::gpui::TextClipboard);
    [[nodiscard]] std::expected<std::string,std::string> selected_text(bool location_only=false) const;
    bool copy_selected(bool location_only=false);
    [[nodiscard]] const std::string& clipboard_error() const noexcept { return clipboard_error_; }
    [[nodiscard]] const std::shared_ptr<gpui_session::LocalDebugSession>& debug_session() const noexcept { return debug_session_; }
    [[nodiscard]] const std::shared_ptr<cx::gpui::DataTableState>& session_properties() const noexcept { return session_properties_; }
    [[nodiscard]] const std::shared_ptr<cx::gpui::TextEditorState>& session_output() const noexcept { return session_output_; }
    bool set_debug_session(std::shared_ptr<gpui_session::LocalDebugSession>,std::string& error);
    bool poll_debug_session();
    bool apply_action(const cx::gpui::Action&);
    [[nodiscard]] std::string title() const;
    [[nodiscard]] std::string status() const;
    [[nodiscard]] std::string command_return_focus() const;
private:
    WorkbenchState(const DebugMaterials&,std::string key);
    void build_sources();
    void register_panels();
    void refresh_lines();
    void refresh_properties();
    void refresh_location();
    void refresh_preview();
    bool clipboard_failure(std::string);
    bool refresh_debug_session();
    DebugMaterials materials_;
    std::string key_,source_filter_;
    std::optional<std::string> unit_filter_;
    std::optional<std::uint64_t> selected_;
    bool source_truncated_{},source_filter_active_{};
    std::map<cx::gpui::TreeNodeId,std::pair<std::string,std::string>> source_nodes_;
    std::map<cx::gpui::TreeNodeId,std::string> unit_nodes_;
    std::map<std::string,std::string> source_text_;
    std::shared_ptr<cx::gpui::DockWorkbenchState> dock_;
    std::shared_ptr<cx::gpui::TreeTableState> sources_;
    std::shared_ptr<cx::gpui::DataTableState> lines_,properties_,issues_;
    std::shared_ptr<cx::gpui::TextEditorState> preview_;
    std::shared_ptr<cx::gpui::TextEditorFindState> find_;
    std::shared_ptr<cx::gpui::TextEditorGoToLineState> navigation_;
    std::shared_ptr<cx::gpui::BreadcrumbState> location_;
    std::shared_ptr<cx::gpui::ToastQueue> notifications_;
    std::shared_ptr<cx::gpui::MenuBarState> menus_;
    cx::gpui::CommandPaletteElement palette_{24002};
    cx::gpui::TextClipboard clipboard_;
    std::string clipboard_error_;
    std::shared_ptr<gpui_session::LocalDebugSession> debug_session_;
    std::shared_ptr<cx::gpui::DataTableState> session_properties_;
    std::shared_ptr<cx::gpui::TextEditorState> session_output_;
    std::uint64_t session_revision_{};
};

class Workbench : public cx::gpui::Styled<Workbench> {
public:
    explicit Workbench(const DebugMaterials&,std::string key="cxdbg-workbench");
    explicit Workbench(std::shared_ptr<WorkbenchState>);
    [[nodiscard]] const std::shared_ptr<WorkbenchState>& state() const noexcept { return state_; }
    [[nodiscard]] cx::gpui::Element render(cx::gpui::Context<Workbench>&);
    [[nodiscard]] cx::gpui::ElementAccessibilityMetadataLookup accessibility(std::uint64_t base) const;
    [[nodiscard]] std::optional<cx::gpui::Action> accessibility_action(
        std::string_view,const cx::gpui::AccessibilityAction&) const;
private:
    std::shared_ptr<WorkbenchState> state_;
};

std::vector<cx::gpui::KeyBinding> key_bindings();

} // namespace cx::debug::gpui_workbench
