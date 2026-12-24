// SPDX-License-Identifier: Apache-2.0
#include "cxdbg_gpui_workbench.hpp"

#include <sstream>
#include <set>

namespace cx::debug::gpui_workbench {
using namespace cx::gpui;
namespace {
std::string basename(std::string_view source) {
    const auto slash=source.find_last_of("/\\");
    auto result=std::string(slash==std::string_view::npos?source:source.substr(slash+1));
    return result.empty()?std::string(source):result;
}
std::string hex(std::uint64_t number) {
    std::ostringstream text; text<<"0x"<<std::hex<<number; return text.str();
}
std::string issue_text(const Json& issue) {
    if(issue.is_string()) return issue.get<std::string>();
    for(const auto* field:{"message","reason","detail"})
        if(issue.is_object() && issue.contains(field) && issue[field].is_string()) return issue[field].get<std::string>();
    return issue.dump();
}
DataTableStyle property_style(std::string label) {
    DataTableStyle style; style.accessible_label=std::move(label); style.sort_columns=false; return style;
}
}

std::shared_ptr<WorkbenchState> WorkbenchState::create(const DebugMaterials& materials,std::string key) {
    auto result=std::shared_ptr<WorkbenchState>(new WorkbenchState(materials,std::move(key)));
    result->register_panels();
    result->menus_->set_dispatch([weak=std::weak_ptr<WorkbenchState>(result)](const Action& action) {
        const auto owner=weak.lock(); return owner && owner->apply_action(action);
    });
    result->palette_.set_dispatch([weak=std::weak_ptr<WorkbenchState>(result)](const Action& action) {
        const auto owner=weak.lock(); return owner && owner->apply_action(action);
    });
    return result;
}
WorkbenchState::WorkbenchState(const DebugMaterials& materials,std::string key)
    :materials_(materials),key_(std::move(key)),dock_(std::make_shared<DockWorkbenchState>()),
     lines_(std::make_shared<DataTableState>(
        std::vector<DataTableColumn>{{"Recorded source",280,100,600},{"Line",80,60,180},
            {"Offset",120,80,200},{"Length",80,50,140},{"Unit",140,80,400}})),
     properties_(std::make_shared<DataTableState>(
        std::vector<DataTableColumn>{{"Property",140,80,240},{"Value",300,80,800}})),
     issues_(std::make_shared<DataTableState>(
        std::vector<DataTableColumn>{{"Issue",80,60,140},{"Details",720,160,1400}})),
     preview_(std::make_shared<TextEditorState>(24001,TextEditorStyle{},1U<<20)),
     find_(std::make_shared<TextEditorFindState>(preview_,24003)),
     navigation_(std::make_shared<TextEditorGoToLineState>(preview_,24004)),
     location_(std::make_shared<BreadcrumbState>()),notifications_(std::make_shared<ToastQueue>(5)),
     debug_session_(std::make_shared<gpui_session::LocalDebugSession>()),
     session_properties_(std::make_shared<DataTableState>(
        std::vector<DataTableColumn>{{"Session",180,100,300},{"Value",560,160,1200}})),
     session_output_(std::make_shared<TextEditorState>(24005,TextEditorStyle{},1U<<20)) {
    if(key_.empty()) throw std::invalid_argument("debug workbench requires a key");
    preview_->set_read_only(true);
    session_output_->set_read_only(true);
    (void)preview_->set_text("Source not loaded");
    build_sources();
    std::vector<DataTableRow> issue_rows;
    if(materials_.issues.is_array()) {
        std::uint64_t id=1;
        for(const auto& issue:materials_.issues) issue_rows.push_back({id++,{std::to_string(id-1),issue_text(issue)}});
    }
    if(issue_rows.empty()) issue_rows.push_back({1,{"","No material issues"}});
    (void)issues_->set_rows(std::move(issue_rows));
    refresh_lines();
    menus_=std::make_shared<MenuBarState>(std::vector<MenuBarMenu>{
        {1,"View",{MenuItem::action("Recorded lines","view.materials"),
            MenuItem::action("Sources","view.sources"),MenuItem::action("Properties","view.properties"),
            MenuItem::action("Material issues","view.issues"),MenuItem::separator(),
            MenuItem::action("Show loaded source","view.source","Ctrl+Enter"),
            MenuItem::action("Find in loaded source","view.find","Ctrl+F"),
            MenuItem::action("Commands...","view.commands","Ctrl+Space")}},
        {2,"Navigate",{MenuItem::action("All sources","materials.all","Ctrl+Backspace"),
            MenuItem::action("First recorded line","materials.first",{},!materials_.lines.empty()),
            MenuItem::action("Go to loaded source line","view.go-to-line","Ctrl+G")}},
        {3,"Edit",{MenuItem::action("Copy recorded line","materials.copy","Ctrl+C"),
            MenuItem::action("Copy recorded location","materials.copy-location","Ctrl+Shift+C")}},
        {4,"Debug",{MenuItem::action("Start owned program","debug.start"),
            MenuItem::action("Continue owned program","debug.continue","F5"),
            MenuItem::action("Step one instruction","debug.step","Shift+F6"),
            MenuItem::action("Pause owned program","debug.pause","F6"),
            MenuItem::action("Stop owned program","debug.stop","Shift+F5")}}
    },std::vector<MenuCommand>{
        {"view.materials",Action::of(DockOpenPanel{"materials",{}})},
        {"view.sources",Action::of(DockOpenPanel{"sources",{}})},
        {"view.properties",Action::of(DockOpenPanel{"properties",{}})},
        {"view.issues",Action::of(DockOpenPanel{"issues",{}})},
        {"view.source",Action::of(ShowSource{})},
        {"view.find",Action::of(FindOpen{})},
        {"view.go-to-line",Action::of(GoToLineOpen{})},
        {"view.commands",Action::of(gpui_material_view::ToggleCommands{})},
        {"materials.all",Action::of(gpui_material_view::ClearFilter{})},
        {"materials.first",Action::of(SelectLine{1})},
        {"materials.copy",Action::of(CopyRecordedLine{})},
        {"materials.copy-location",Action::of(CopyRecordedLocation{})},
        {"debug.start",Action::of(StartDebugSession{})},
        {"debug.continue",Action::of(ContinueDebugSession{})},
        {"debug.step",Action::of(StepDebugSession{})},
        {"debug.pause",Action::of(PauseDebugSession{})},
        {"debug.stop",Action::of(StopDebugSession{})}
    });
    std::vector<PaletteCommand> commands{
        {"view.materials","Show recorded lines",Action::of(DockOpenPanel{"materials",{}})},
        {"view.sources","Show sources",Action::of(DockOpenPanel{"sources",{}})},
        {"view.properties","Show properties",Action::of(DockOpenPanel{"properties",{}})},
        {"view.issues","Show material issues",Action::of(DockOpenPanel{"issues",{}})},
        {"view.source","Show loaded source",Action::of(ShowSource{}),"Ctrl+Enter"},
        {"view.find","Find in loaded source",Action::of(FindOpen{}),"Ctrl+F"},
        {"view.go-to-line","Go to loaded source line",Action::of(GoToLineOpen{}),"Ctrl+G"},
        {"materials.copy","Copy recorded line",Action::of(CopyRecordedLine{}),"Ctrl+C"},
        {"materials.copy-location","Copy recorded location",Action::of(CopyRecordedLocation{}),"Ctrl+Shift+C"},
        {"debug.start","Start owned program",Action::of(StartDebugSession{})},
        {"debug.continue","Continue owned program",Action::of(ContinueDebugSession{}),"F5"},
        {"debug.step","Step one instruction",Action::of(StepDebugSession{}),"Shift+F6"},
        {"debug.pause","Pause owned program",Action::of(PauseDebugSession{}),"F6"},
        {"debug.stop","Stop owned program",Action::of(StopDebugSession{}),"Shift+F5"},
        {"materials.all","Show all sources",Action::of(gpui_material_view::ClearFilter{}),"Ctrl+Backspace"},
        {"materials.first","Select first recorded line",Action::of(SelectLine{1}),{},"Materials",!materials_.lines.empty()}
    };
    std::set<std::string> sources;
    for(const auto& line:materials_.lines) {
        if(line.source.empty() || line.source.find('\0')!=std::string::npos || !sources.insert(line.source).second) continue;
        if(commands.size()==256) break;
        commands.emplace_back("source/"+std::to_string(sources.size()),"Filter source: "+line.source,
            Action::of(gpui_material_view::FilterRecordedSource{line.source}),"","Recorded source");
    }
    (void)palette_.replace_commands(std::move(commands));
    (void)refresh_debug_session();
    if(source_truncated_) (void)notifications_->push("Source list reached its display limit",ToastSeverity::warning);
}
std::string WorkbenchState::title() const {
    const auto program=materials_.program.filename().generic_string();
    return program.empty()?"Debug materials":program;
}
std::string WorkbenchState::status() const {
    return materials_.status+"  |  "+materials_.format+"  |  "+materials_.address_kind+
        "  |  "+std::to_string(lines_->model().rows().size())+" recorded line rows"+
        (clipboard_error_.empty()?"":"  |  Clipboard: "+clipboard_error_)+
        "  |  Debug: "+debug_session_->status();
}
std::string WorkbenchState::command_return_focus() const {
    const auto active=dock_->active_panel();
    if(active=="source") return text_editor_input_id(key_+"/preview");
    if(active=="materials") return key_+"/lines";
    if(active=="sources") return key_+"/sources/grid";
    if(active=="properties") return key_+"/properties";
    if(active=="issues") return key_+"/issues";
    const auto header=dock_panel_tab_id(key_+"/dock",*dock_,active);
    return header.empty()?key_+"/lines":header;
}
const MaterialLine* WorkbenchState::selected_line() const noexcept {
    return selected_ && *selected_ && *selected_<=materials_.lines.size()?&materials_.lines[*selected_-1]:nullptr;
}
void WorkbenchState::build_sources() {
    using SourceKey=std::pair<std::string,std::string>;
    std::map<SourceKey,std::size_t> counts;
    for(const auto& line:materials_.lines) ++counts[{line.unit,line.source}];
    std::vector<TreeTableRow> rows{{1,0,{"Recorded sources",std::to_string(counts.size()),""},true}};
    std::map<std::string,TreeNodeId> units;
    TreeNodeId next=2;
    for(const auto& [source,count]:counts) {
        const auto& [unit,file]=source;
        const auto existing=units.find(unit);
        const auto needed=existing==units.end()?2U:1U;
        if(rows.size()+needed>TreeTableState::capacity) { source_truncated_=true; break; }
        TreeNodeId parent;
        if(existing==units.end()) {
            parent=next++; units.emplace(unit,parent);
            unit_nodes_.emplace(parent,unit);
            rows.push_back({parent,1,{unit.empty()?"(no unit)":unit,"",""},true});
        } else parent=existing->second;
        const auto id=next++;
        rows.push_back({id,parent,{file.empty()?"(no recorded source)":file,std::to_string(count),unit},true});
        source_nodes_.emplace(id,std::make_pair(file,unit));
    }
    sources_=std::make_shared<TreeTableState>(
        std::vector<DataTableColumn>{{"Source / unit",250,100,800},{"Rows",70,50,120},{"Unit",100,60,500}},
        std::move(rows),26,260,1);
}
bool WorkbenchState::filter_source(std::string source,std::optional<std::string> unit) {
    const auto known=std::any_of(materials_.lines.begin(),materials_.lines.end(),[&](const MaterialLine& line) {
        return line.source==source && (!unit || line.unit==*unit);
    });
    if(!known) return false;
    source_filter_=std::move(source); source_filter_active_=true; unit_filter_=std::move(unit);
    refresh_lines(); return true;
}
void WorkbenchState::clear_filter() {
    source_filter_.clear(); source_filter_active_=false; unit_filter_.reset();
    (void)sources_->select({});
    refresh_lines();
}
bool WorkbenchState::select_source_node(std::optional<TreeNodeId> id) {
    if(!id || *id==1) {
        clear_filter();
        if(id) (void)sources_->select(*id);
        return true;
    }
    if(const auto unit=unit_nodes_.find(*id);unit!=unit_nodes_.end()) {
        source_filter_.clear(); source_filter_active_=false; unit_filter_=unit->second;
        refresh_lines(); return true;
    }
    const auto source=source_nodes_.find(*id);
    if(source==source_nodes_.end()) return false;
    return filter_source(source->second.first,source->second.second);
}
void WorkbenchState::refresh_lines() {
    std::vector<DataTableRow> rows;
    for(std::size_t index=0;index<materials_.lines.size();++index) {
        const auto& line=materials_.lines[index];
        if((source_filter_active_ && line.source!=source_filter_) || (unit_filter_ && line.unit!=*unit_filter_)) continue;
        rows.push_back({index+1,{line.source,std::to_string(line.line)+
            (line.column?":"+std::to_string(*line.column):""),hex(line.offset),std::to_string(line.length),line.unit}});
    }
    (void)lines_->set_rows(std::move(rows));
    auto selected=lines_->model().selected_id();
    if(!selected && !lines_->model().rows().empty()) selected=lines_->model().rows().front().id;
    (void)select_line(selected);
}
bool WorkbenchState::select_line(std::optional<std::uint64_t> id) {
    if(id && (!*id || *id>materials_.lines.size())) return false;
    if(!lines_->select(id)) return false;
    selected_=id;
    refresh_properties(); refresh_location(); refresh_preview();
    return true;
}
void WorkbenchState::refresh_properties() {
    std::vector<DataTableRow> rows{
        {1,{"Program",materials_.program.generic_string()}},{2,{"Format",materials_.format}},
        {3,{"Address kind",materials_.address_kind}},{4,{"Status",materials_.status}}};
    if(const auto* line=selected_line()) {
        rows.push_back({5,{"Recorded source",line->source}});
        rows.push_back({6,{"Unit",line->unit}});
        rows.push_back({7,{"Line",std::to_string(line->line)}});
        rows.push_back({8,{"Column",line->column?std::to_string(*line->column):"Unavailable"}});
        rows.push_back({9,{"Offset",hex(line->offset)}});
        rows.push_back({10,{"Length",std::to_string(line->length)}});
    }
    (void)properties_->set_rows(std::move(rows));
}
void WorkbenchState::refresh_location() {
    std::vector<BreadcrumbItem> path{{1,title(),materials_.program.generic_string(),true}};
    if(const auto* line=selected_line();line && !line->source.empty())
        path.push_back({2,basename(line->source),line->source,true});
    (void)location_->set_path(std::move(path));
}
void WorkbenchState::refresh_preview() {
    const auto* line=selected_line();
    const auto text=line?source_text_.find(line->source):source_text_.end();
    if(text==source_text_.end()) {
        (void)preview_->set_text(line?"Source not loaded: "+line->source:"No recorded line selected");
        (void)preview_->set_selection(0,0); return;
    }
    (void)preview_->set_text(text->second);
    if(line->line && line->line<=preview_->line_count()) {
        const auto begin=preview_->buffer().line_start(line->line-1);
        const auto next=preview_->text().find('\n',begin);
        (void)preview_->set_selection(begin,next==std::string::npos?preview_->text().size():next);
    } else (void)preview_->set_selection(0,0);
}
bool WorkbenchState::provide_source(std::string recorded_source,std::string text,std::string& error) {
    error.clear();
    const auto known=std::any_of(materials_.lines.begin(),materials_.lines.end(),[&](const MaterialLine& line) {
        return line.source==recorded_source;
    });
    if(!known) { error="Source is not present in these debug materials"; return false; }
    TextBuffer input(1U<<20,0,0);
    const auto accepted=input.set_text(text,TextBuffer::NewlineMode::normalize_crlf);
    if(accepted!=TextBuffer::Status::ok) {
        error=accepted==TextBuffer::Status::too_large?"Source exceeds the preview byte budget":"Source requires valid UTF-8 with LF or CRLF";
        return false;
    }
    source_text_.insert_or_assign(std::move(recorded_source),input.text());
    refresh_preview(); return true;
}
bool WorkbenchState::show_source(std::string& error) {
    error.clear();
    const auto* line=selected_line();
    if(!line) error="Select a recorded line first";
    else if(!source_text_.contains(line->source)) error="Source not loaded: "+line->source;
    else if(line->line>preview_->line_count()) error="Recorded line exceeds the loaded source";
    if(!error.empty()) { (void)notifications_->push(error,ToastSeverity::warning); return false; }
    refresh_preview();
    (void)dock_->open_panel("source",DockRegion::center);
    return true;
}
void WorkbenchState::set_clipboard(TextClipboard clipboard) {
    preview_->set_clipboard(clipboard);
    find_->field().set_clipboard(clipboard);
    navigation_->field().set_clipboard(clipboard);
    palette_.state()->field().set_clipboard(clipboard);
    session_output_->set_clipboard(clipboard);
    clipboard_=std::move(clipboard); clipboard_error_.clear();
}
std::expected<std::string,std::string> WorkbenchState::selected_text(bool location_only) const {
    const auto* line=selected_line();
    if(!line) return std::unexpected("Select a recorded line first");
    constexpr std::size_t limit=1U<<20;
    const auto valid=[&](std::string_view text) {
        return text.size()<=limit && cx::TextView::check(text).has_value() && text.find('\0')==std::string_view::npos;
    };
    if(!valid(line->source) || !valid(line->unit) || !valid(materials_.address_kind))
        return std::unexpected("Recorded text exceeds its copy bound or is not UTF-8 text");
    std::string result;
    if(location_only) {
        if(line->source.empty()) return std::unexpected("Selected record has no source identity");
        result=line->source+":"+std::to_string(line->line);
        if(line->column) result+=":"+std::to_string(*line->column);
    } else {
        Json row{{"source",line->source},{"unit",line->unit},{"line",line->line},
            {"offset",line->offset},{"length",line->length},{"addressKind",materials_.address_kind}};
        row["column"]=line->column?Json(*line->column):Json(nullptr);
        result=row.dump(2);
    }
    if(result.size()>limit) return std::unexpected("Copied record exceeds its byte bound");
    return result;
}
bool WorkbenchState::clipboard_failure(std::string error) {
    clipboard_error_=std::move(error);
    (void)notifications_->push(clipboard_error_,ToastSeverity::error);
    return false;
}
bool WorkbenchState::copy_selected(bool location_only) {
    const auto text=selected_text(location_only);
    if(!text) return clipboard_failure(text.error());
    if(!clipboard_.write) return clipboard_failure("Clipboard provider is not installed");
    const auto copied=clipboard_.write(*text);
    if(!copied) return clipboard_failure(copied.error());
    clipboard_error_.clear(); return true;
}
bool WorkbenchState::set_debug_session(std::shared_ptr<gpui_session::LocalDebugSession> session,std::string& error) {
    error.clear();
    if(!session) { error="Owned debug session is required"; return false; }
    if(debug_session_->active()) { error="Stop the current owned program before replacing its session"; return false; }
    debug_session_=std::move(session); session_revision_=0;
    (void)refresh_debug_session();
    if(debug_session_->configured()) {
        (void)dock_->open_panel("session",DockRegion::bottom);
        (void)dock_->open_panel("output",DockRegion::bottom);
    }
    return true;
}
bool WorkbenchState::refresh_debug_session() {
    if(session_revision_==debug_session_->revision()) return false;
    session_revision_=debug_session_->revision();
    const auto& session=*debug_session_;
    std::vector<DataTableRow> rows{
        {1,{"Program",session.configured()?gpui_session::path_text(session.options().program):"Not selected"}},
        {2,{"Working directory",session.configured()?gpui_session::path_text(session.options().directory):"Not selected"}},
        {3,{"State",session.status()}},
        {4,{"Owned process",session.process_id()?std::to_string(session.process_id()):"Not launched"}},
        {5,{"Last stopped thread",session.stopped_thread()?std::to_string(session.stopped_thread()):"Unavailable"}},
        {6,{"Exit code",session.exit_code()?std::to_string(*session.exit_code()):"Not reported"}},
        {7,{"Control scope",session.all_threads_controlled()?"All owned threads":"Backend does not report all-thread control"}},
        {8,{"Last output channel",session.last_output_channel()}},
        {9,{"Output bytes omitted",std::to_string(session.dropped_output_bytes())}},
        {10,{"Events omitted",std::to_string(session.dropped_events())}},
        {11,{"Last error",session.error()}}
    };
    (void)session_properties_->set_rows(std::move(rows));
    if(session_output_->text()!=session.output()) {
        (void)session_output_->set_text(session.output());
        (void)session_output_->set_selection(session_output_->text().size(),session_output_->text().size());
    }
    return true;
}
bool WorkbenchState::poll_debug_session() {
    (void)debug_session_->poll();
    return refresh_debug_session();
}
bool WorkbenchState::apply_action(const Action& action) {
    const auto target=[&](std::string focus) {
        if(palette_.is_open()) palette_.state()->set_return_focus(std::move(focus));
    };
    const bool start=action.name==StartDebugSession::action_name && action.get<StartDebugSession>();
    const bool pause=action.name==PauseDebugSession::action_name && action.get<PauseDebugSession>();
    const bool resume=action.name==ContinueDebugSession::action_name && action.get<ContinueDebugSession>();
    const bool step=action.name==StepDebugSession::action_name && action.get<StepDebugSession>();
    const bool stop=action.name==StopDebugSession::action_name && action.get<StopDebugSession>();
    const bool automatic=action.name==ContinueOrStartDebugSession::action_name && action.get<ContinueOrStartDebugSession>();
    if(start || pause || resume || step || stop || automatic) {
        bool accepted=false;
        if(start || (automatic && debug_session_->can_start())) accepted=debug_session_->start();
        else if(pause) accepted=debug_session_->pause();
        else if(step) accepted=debug_session_->step();
        else if(stop) accepted=debug_session_->stop();
        else accepted=debug_session_->resume();
        (void)refresh_debug_session();
        if(!accepted) { (void)notifications_->push(debug_session_->error(),ToastSeverity::error); return false; }
        (void)dock_->open_panel("output",DockRegion::bottom);
        target(text_editor_input_id(key_+"/output"));
        return true;
    }
    if(action.get<CopyRecordedLine>() && action.name==CopyRecordedLine::action_name) {
        if(!copy_selected(false)) return false;
        target(key_+"/lines"); return true;
    }
    if(action.get<CopyRecordedLocation>() && action.name==CopyRecordedLocation::action_name) {
        if(!copy_selected(true)) return false;
        target(key_+"/lines"); return true;
    }
    if(const auto* open=action.get<DockOpenPanel>();open && action.name==DockOpenPanel::action_name) {
        if(!dock_->open_panel(open->id,open->region)) return false;
        target(dock_panel_tab_id(key_+"/dock",*dock_,open->id)); return true;
    }
    if(action.get<gpui_material_view::ClearFilter>() && action.name==gpui_material_view::ClearFilter::action_name) {
        clear_filter(); (void)dock_->activate_panel("materials"); target(key_+"/lines"); return true;
    }
    if(const auto* filter=action.get<gpui_material_view::FilterRecordedSource>();
       filter && action.name==gpui_material_view::FilterRecordedSource::action_name) {
        if(!filter_source(filter->source)) return false;
        (void)dock_->activate_panel("materials"); target(key_+"/lines"); return true;
    }
    if(const auto* select=action.get<SelectLine>();select && action.name==SelectLine::action_name) {
        if(!select_line(select->id)) return false;
        (void)dock_->activate_panel("materials"); target(data_table_row_id(key_+"/lines",select->id)); return true;
    }
    if(action.get<ShowSource>() && action.name==ShowSource::action_name) {
        std::string error;
        if(!show_source(error)) return false;
        target(text_editor_input_id(key_+"/preview")); return true;
    }
    if(const auto* open=action.get<FindOpen>();open && action.name==FindOpen::action_name) {
        std::string error;
        if(!show_source(error)) return false;
        (void)find_->open(open->use_selection); target(find_query_id()); return true;
    }
    if(action.get<GoToLineOpen>() && action.name==GoToLineOpen::action_name) {
        std::string error;
        if(!show_source(error)) return false;
        (void)navigation_->open(); target(navigation_query_id()); return true;
    }
    if(action.get<gpui_material_view::ToggleCommands>() && action.name==gpui_material_view::ToggleCommands::action_name) {
        if(palette_.is_open()) palette_.state()->close();
        else {
            (void)menus_->close(false);
            palette_.state()->open(command_return_focus());
        }
        return true;
    }
    return false;
}

void WorkbenchState::register_panels() {
    const auto weak=weak_from_this();
    (void)dock_->register_panel(DockPanel("sources","Sources",
        [weak](const DockPanelContext& context) {
            const auto owner=weak.lock();
            if(!owner) return text("Debug view closed");
            TreeTableStyle options; options.table.accessible_label="Recorded sources";
            return TreeTableElement(owner->key_+"/sources",owner->sources_,options).on_changed(
                [weak,context](const TreeTableChanged& event,EventContext&) {
                    if(const auto owner=weak.lock()) {
                        if(event.kind==TreeTableChanged::Kind::selection ||
                           (event.kind==TreeTableChanged::Kind::expansion && event.previous!=event.selected))
                            (void)owner->select_source_node(event.selected);
                        if(event.selected && (event.kind==TreeTableChanged::Kind::selection || event.kind==TreeTableChanged::Kind::expansion))
                            context.request_focus(tree_table_row_id(owner->key_+"/sources",*event.selected));
                        else context.notify();
                    }
                }).render();
        },true,true),DockRegion::left);
    (void)dock_->register_panel(DockPanel("materials","Recorded lines",
        [weak](const DockPanelContext& context) {
            const auto owner=weak.lock();
            if(!owner) return text("Debug view closed");
            DataTableStyle options; options.accessible_label="Recorded line materials";
            return DataTableElement(owner->key_+"/lines",owner->lines_,options).on_changed(
                [weak,context](const DataTableChanged& event,EventContext&) {
                    if(const auto owner=weak.lock()) {
                        if(event.kind==DataTableChanged::Kind::selection) (void)owner->select_line(event.selected);
                        if(event.kind==DataTableChanged::Kind::selection && event.selected)
                            context.request_focus(data_table_row_id(owner->key_+"/lines",*event.selected));
                        else context.notify();
                    }
                }).render().key_context("cxdbg-recorded-lines");
        },false,true),DockRegion::center);
    (void)dock_->register_panel(DockPanel("source","Source",
        [weak](const DockPanelContext& context) {
            const auto owner=weak.lock();
            if(!owner) return text("Debug view closed");
            const auto key=owner->key_+"/source-editor";
            return NavigableTextEditorElement(key,owner->find_,owner->navigation_,owner->key_+"/preview","Loaded source").on_find_changed(
                [context,key,editor=owner->key_+"/preview"](const TextFindChanged& event,EventContext&) {
                    if(event.focus==TextFindChanged::Focus::query) context.request_focus(text_find_query_id(key+"/find"));
                    else if(event.focus==TextFindChanged::Focus::editor) context.request_focus(text_editor_input_id(editor));
                    else context.notify();
                }).on_navigation_changed(
                [context,key,editor=owner->key_+"/preview"](const TextNavigationChanged& event,EventContext&) {
                    if(event.focus==TextNavigationChanged::Focus::query) context.request_focus(go_to_line_query_id(key+"/goto"));
                    else if(event.focus==TextNavigationChanged::Focus::editor) context.request_focus(text_editor_input_id(editor));
                    else context.notify();
                }).on_error([weak,context](const TextEditorElement::ErrorEvent& error,EventContext&) {
                    if(error.result==TextEditorResult::clipboard_error) {
                        if(const auto owner=weak.lock()) (void)owner->clipboard_failure(error.message);
                        context.notify();
                    }
                }).render();
        }),DockRegion::center,false);
    (void)dock_->register_panel(DockPanel("properties","Properties",
        [weak](const DockPanelContext& context) {
            const auto owner=weak.lock();
            if(!owner) return text("Debug view closed");
            return DataTableElement(owner->key_+"/properties",owner->properties_,property_style("Material properties")).on_changed(
                [context](const DataTableChanged&,EventContext&) { context.notify(); }).render();
        }),DockRegion::right);
    (void)dock_->register_panel(DockPanel("issues","Material issues",
        [weak](const DockPanelContext& context) {
            const auto owner=weak.lock();
            if(!owner) return text("Debug view closed");
            return DataTableElement(owner->key_+"/issues",owner->issues_,property_style("Material issues")).on_changed(
                [context](const DataTableChanged&,EventContext&) { context.notify(); }).render();
        }),DockRegion::bottom);
    (void)dock_->register_panel(DockPanel("session","Debug session",
        [weak](const DockPanelContext& context) {
            const auto owner=weak.lock();
            if(!owner) return text("Debug view closed");
            return DataTableElement(owner->key_+"/session",owner->session_properties_,property_style("Owned debug session")).on_changed(
                [context](const DataTableChanged&,EventContext&) { context.notify(); }).render();
        }),DockRegion::bottom,false);
    (void)dock_->register_panel(DockPanel("output","Program output",
        [weak](const DockPanelContext& context) {
            const auto owner=weak.lock();
            if(!owner) return text("Debug view closed");
            return TextEditorElement(owner->key_+"/output",owner->session_output_,"Owned program output").on_changed(
                [context](const TextEditorChanged&,EventContext&) { context.notify(); }).on_error(
                [weak,context](const TextEditorElement::ErrorEvent& error,EventContext&) {
                    if(error.result==TextEditorResult::clipboard_error)
                        if(const auto owner=weak.lock()) { (void)owner->clipboard_failure(error.message); context.notify(); }
                }).render();
        }),DockRegion::bottom,false);
    (void)dock_->activate_panel("materials");
}

Workbench::Workbench(const DebugMaterials& materials,std::string key):Workbench(WorkbenchState::create(materials,std::move(key))) {}
Workbench::Workbench(std::shared_ptr<WorkbenchState> state):state_(std::move(state)) {
    if(!state_) throw std::invalid_argument("debug workbench requires owned state");
    style_.width=percent(100); style_.height=percent(100);
}
Element Workbench::render(Context<Workbench>& cx) {
    const auto state=state_;
    const auto key=state->key();
    auto root=div().id(key).style(style_).flex_col().key_context("cxdbg-workbench")
        .bg(rgb(0x171c24)).text_color(rgb(0xe9eff8));
    root.capture_input(cx.listener([](Workbench& model,const InputEvent& event,Context<Workbench>& cx) {
        if(model.state_->menus()->dismiss_outside(event)) cx.notify();
        (void)model.state_->palette().observe_outside(cx,event);
    }));
    const auto invoke_debug=[](Workbench& model,const Action& action,Context<Workbench>& cx) {
        if(model.state_->apply_action(action)) cx.request_focus(text_editor_input_id(model.state_->key()+"/output"));
        cx.notify();
    };
    auto menu=MenuBarElement(key+"/menus",state->menus());
    menu.tab_exit(key+"/lines",breadcrumb_item_id(key+"/location",1));
    menu.on_changed(cx.listener([](Workbench& model,const MenuBarChanged& event,Context<Workbench>& cx) {
        const auto key=model.state_->key();
        std::string target;
        if(event.kind==MenuBarChanged::Kind::command && event.command) {
            if(const auto* open=event.command->get<DockOpenPanel>())
                target=dock_panel_tab_id(key+"/dock",*model.state_->dock(),open->id);
            else if(event.command->get<ShowSource>()) target=text_editor_input_id(key+"/preview");
            else if(event.command->get<FindOpen>()) target=model.state_->find_query_id();
            else if(event.command->get<GoToLineOpen>()) target=model.state_->navigation_query_id();
            else if(event.command->get<StartDebugSession>() || event.command->get<PauseDebugSession>() ||
                    event.command->get<ContinueDebugSession>() || event.command->get<StepDebugSession>() ||
                    event.command->get<StopDebugSession>())
                target=text_editor_input_id(key+"/output");
            else if(event.command->get<gpui_material_view::ToggleCommands>()) target=CommandPaletteElement::query_id(key+"/palette");
            else target=key+"/lines";
        } else target=menu_bar_focus_id(key+"/menus",*model.state_->menus(),event);
        if(!target.empty()) cx.request_focus(std::move(target));
        cx.notify();
    }));
    root.child(menu.render().shrink(0));
    auto location=BreadcrumbElement(key+"/location",state->location());
    location.on_changed(cx.listener([](Workbench& model,const BreadcrumbChanged& event,Context<Workbench>& cx) {
        if(event.kind==BreadcrumbChanged::Kind::navigate && event.current==1) model.state_->clear_filter();
        if(event.focused) cx.request_focus(breadcrumb_item_id(model.state_->key()+"/location",*event.focused));
        cx.notify();
    }));
    root.child(location.render());
    auto commands=div().id(key+"/commands").w_full().h(30).shrink(0).flex_row().gap(6);
    commands.child(div().id(key+"/clear").h_full().px(8).bg(rgb(0x344a64))
        .child(text("All sources").id(key+"/clear-label"))
        .on_click(cx.listener([](Workbench& model,const ClickEvent& click,Context<Workbench>& cx) {
            if(click.button!=MouseButton::left) return;
            (void)model.state_->apply_action(Action::of(gpui_material_view::ClearFilter{})); cx.notify();
        })));
    commands.child(div().id(key+"/show-source").h_full().px(8).bg(rgb(0x344a64)).enabled(state->selected_id().has_value())
        .child(text("Show loaded source").id(key+"/show-source-label"))
        .on_click(cx.listener([](Workbench& model,const ClickEvent& click,Context<Workbench>& cx) {
            if(click.button!=MouseButton::left) return;
            std::string error;
            if(model.state_->show_source(error)) cx.request_focus(text_editor_input_id(model.state_->key()+"/preview"));
            cx.notify();
        })));
    commands.child(div().id(key+"/commands-open").h_full().px(8).bg(rgb(0x344a64))
        .child(text("Commands").id(key+"/commands-open-label"))
        .on_click(cx.listener([](Workbench& model,const ClickEvent& click,Context<Workbench>& cx) {
            if(click.button!=MouseButton::left) return;
            (void)model.state_->menus()->close(false);
            model.state_->palette().open(cx,model.state_->key()+"/palette",model.state_->key()+"/commands-open");
        })));
    root.child(std::move(commands));
    const auto& session=*state->debug_session();
    auto debug_controls=div().id(key+"/debug-controls").w_full().h(32).shrink(0).flex_row().gap(6);
    const auto debug_button=[&](std::string suffix,std::string label,bool enabled,Action action) {
        return div().id(key+"/"+suffix).h_full().px(8).shrink(0).enabled(enabled).bg(rgb(0x344a64))
            .child(text(std::move(label)).id(key+"/"+suffix+"-label"))
            .on_click(cx.listener([invoke_debug,action=std::move(action)](
                Workbench& model,const ClickEvent& click,Context<Workbench>& cx) {
                if(click.button==MouseButton::left) invoke_debug(model,action,cx);
            }));
    };
    debug_controls.child(debug_button("debug-start","Start",session.can_start(),Action::of(StartDebugSession{})));
    debug_controls.child(debug_button("debug-pause","Pause",session.can_pause(),Action::of(PauseDebugSession{})));
    debug_controls.child(debug_button("debug-continue","Continue",session.can_resume(),Action::of(ContinueDebugSession{})));
    debug_controls.child(debug_button("debug-step","Step",session.can_step(),Action::of(StepDebugSession{})));
    debug_controls.child(debug_button("debug-stop","Stop",session.can_stop(),Action::of(StopDebugSession{})));
    debug_controls.child(text(session.status()).id(key+"/debug-state").w(0).grow().h_full());
    root.child(std::move(debug_controls));
    root.child(state->palette().render(cx,key+"/palette"));
    auto dock=DockWorkbenchElement(key+"/dock",state->dock());
    dock.h(0).grow().on_changed(cx.listener([](Workbench& model,const DockWorkbenchChanged& event,Context<Workbench>& cx) {
        if(!event.focus_target.empty()) cx.request_focus(event.focus_target);
        else if(event.focus_active) {
            const auto target=dock_panel_tab_id(model.state_->key()+"/dock",*model.state_->dock(),model.state_->dock()->active_panel());
            if(!target.empty()) cx.request_focus(target);
        }
        cx.notify();
    }));
    root.child(dock.render());
    root.child(text(state->status()).id(key+"/status").h(24).shrink(0).text_color(rgb(0xaebed3)));
    if(!state->notifications()->empty()) {
        ToastStyle options; options.height=42; options.font_size=13;
        auto stack=ToastStackElement(key+"/notifications",state->notifications(),options);
        stack.h(static_cast<float>(state->notifications()->items().size())*(options.height+options.gap)-options.gap).shrink(0);
        stack.on_changed(cx.listener([](Workbench&,const ToastChanged&,Context<Workbench>& cx) { cx.notify(); }));
        root.child(stack.render());
    }
    root.on_action<gpui_material_view::ClearFilter>(cx.listener(
        [](Workbench& model,const gpui_material_view::ClearFilter&,Context<Workbench>& cx) {
            (void)model.state_->apply_action(Action::of(gpui_material_view::ClearFilter{})); cx.notify();
        }));
    root.on_action<gpui_material_view::FilterRecordedSource>(cx.listener(
        [](Workbench& model,const gpui_material_view::FilterRecordedSource& action,Context<Workbench>& cx) {
            if(model.state_->apply_action(Action::of(action))) cx.notify(); else cx.propagate();
        }));
    root.on_action<SelectLine>(cx.listener([](Workbench& model,const SelectLine& action,Context<Workbench>& cx) {
        if(!model.state_->apply_action(Action::of(action))) { cx.propagate(); return; }
        cx.request_focus(data_table_row_id(model.state_->key()+"/lines",action.id)); cx.notify();
    }));
    root.on_action<ShowSource>(cx.listener([](Workbench& model,const ShowSource&,Context<Workbench>& cx) {
        if(model.state_->apply_action(Action::of(ShowSource{}))) cx.request_focus(text_editor_input_id(model.state_->key()+"/preview"));
        cx.notify();
    }));
    root.on_action<FindOpen>(cx.listener([](Workbench& model,const FindOpen& action,Context<Workbench>& cx) {
        if(!model.state_->apply_action(Action::of(action))) { cx.notify(); return; }
        cx.request_focus(model.state_->find_query_id()); cx.notify();
    }));
    root.on_action<GoToLineOpen>(cx.listener([](Workbench& model,const GoToLineOpen&,Context<Workbench>& cx) {
        if(model.state_->apply_action(Action::of(GoToLineOpen{}))) cx.request_focus(model.state_->navigation_query_id());
        cx.notify();
    }));
    root.on_action<CopyRecordedLine>(cx.listener([](Workbench& model,const CopyRecordedLine&,Context<Workbench>& cx) {
        (void)model.state_->apply_action(Action::of(CopyRecordedLine{})); cx.notify();
    }));
    root.on_action<CopyRecordedLocation>(cx.listener([](Workbench& model,const CopyRecordedLocation&,Context<Workbench>& cx) {
        (void)model.state_->apply_action(Action::of(CopyRecordedLocation{})); cx.notify();
    }));
    root.on_action<StartDebugSession>(cx.listener([invoke_debug](Workbench& model,const StartDebugSession& action,Context<Workbench>& cx) {
        invoke_debug(model,Action::of(action),cx);
    }));
    root.on_action<PauseDebugSession>(cx.listener([invoke_debug](Workbench& model,const PauseDebugSession& action,Context<Workbench>& cx) {
        invoke_debug(model,Action::of(action),cx);
    }));
    root.on_action<ContinueDebugSession>(cx.listener([invoke_debug](Workbench& model,const ContinueDebugSession& action,Context<Workbench>& cx) {
        invoke_debug(model,Action::of(action),cx);
    }));
    root.on_action<StepDebugSession>(cx.listener([invoke_debug](Workbench& model,const StepDebugSession& action,Context<Workbench>& cx) {
        invoke_debug(model,Action::of(action),cx);
    }));
    root.on_action<StopDebugSession>(cx.listener([invoke_debug](Workbench& model,const StopDebugSession& action,Context<Workbench>& cx) {
        invoke_debug(model,Action::of(action),cx);
    }));
    root.on_action<ContinueOrStartDebugSession>(cx.listener([invoke_debug](Workbench& model,const ContinueOrStartDebugSession& action,Context<Workbench>& cx) {
        invoke_debug(model,Action::of(action),cx);
    }));
    root.on_action<DockOpenPanel>(cx.listener([](Workbench& model,const DockOpenPanel& action,Context<Workbench>& cx) {
        if(!model.state_->apply_action(Action::of(action))) { cx.propagate(); return; }
        cx.request_focus(dock_panel_tab_id(model.state_->key()+"/dock",*model.state_->dock(),action.id)); cx.notify();
    }));
    root.on_action<MenuBarOpen>(cx.listener([](Workbench& model,const MenuBarOpen& action,Context<Workbench>& cx) {
        const auto key=model.state_->key();
        if(model.state_->palette().is_open()) model.state_->palette().state()->close();
        if(!model.state_->menus()->open(action.id,action.return_focus.empty()?key+"/lines":action.return_focus)) {
            cx.propagate(); return;
        }
        cx.request_focus(menu_bar_focus_id(key+"/menus",*model.state_->menus(),model.state_->menus()->last_change())); cx.notify();
    }));
    root.on_action<gpui_material_view::ToggleCommands>(cx.listener(
        [](Workbench& model,const gpui_material_view::ToggleCommands& action,Context<Workbench>& cx) {
            (void)model.state_->apply_action(Action::of(action));
            const auto& palette=model.state_->palette();
            cx.request_focus(palette.is_open()?CommandPaletteElement::query_id(model.state_->key()+"/palette"):
                             palette.state()->return_focus());
            cx.notify();
        }));
    return root;
}
ElementAccessibilityMetadataLookup Workbench::accessibility(std::uint64_t base) const {
    if(!base) throw std::invalid_argument("debug workbench accessibility requires a nonzero base");
    auto next=base;
    const auto reserve=[&](std::uint64_t count) {
        if(count>std::numeric_limits<std::uint64_t>::max()-next)
            throw std::overflow_error("debug workbench accessibility IDs exhausted");
        const auto start=next; next+=count; return start;
    };
    const auto table_span=[](std::uint64_t maximum,std::size_t columns,std::uint64_t start) {
        const DataTableAccessibilityIds ids(start,columns);
        const auto last=ids.row(maximum);
        const auto tail=2+2*static_cast<std::uint64_t>(columns);
        if(last>std::numeric_limits<std::uint64_t>::max()-tail)
            throw std::overflow_error("debug table accessibility IDs exhausted");
        return last-start+tail;
    };
    const auto key=state_->key();
    const auto root_base=reserve(32);
    const auto location_base=reserve(16);
    std::uint64_t maximum_menu{};
    for(const auto& menu:state_->menus()->menus()) maximum_menu=std::max(maximum_menu,menu.id);
    if(maximum_menu>(std::numeric_limits<std::uint64_t>::max()-8)/2048) throw std::overflow_error("menu AX IDs exhausted");
    const auto menu_base=reserve(8+maximum_menu*2048);
    const auto dock_base=reserve(128+DockWorkbenchState::capacity*12);
    TreeNodeId source_max{};
    for(const auto& row:state_->sources()->rows()) source_max=std::max(source_max,row.id);
    const auto source_base=next;
    (void)reserve(table_span(source_max,state_->sources()->table().model().columns().size(),next)+
                  2+4*state_->sources()->rows().size());
    const auto line_base=next;
    (void)reserve(table_span(state_->materials().lines.size(),state_->lines()->model().columns().size(),next));
    const auto properties_base=next;
    (void)reserve(table_span(10,state_->properties()->model().columns().size(),next));
    const auto issues_base=next;
    (void)reserve(table_span(state_->issues()->model().rows().size(),state_->issues()->model().columns().size(),next));
    const auto session_base=next;
    (void)reserve(table_span(11,state_->session_properties()->model().columns().size(),next));
    const auto output_base=reserve(2);
    const auto preview_base=reserve(32);
    const auto palette_base=reserve(4+state_->palette().state()->commands().size()*3);
    const auto toast_base=next;
    std::vector<ElementAccessibilityMetadataLookup> children;
    TreeTableStyle source_options; source_options.table.accessible_label="Recorded sources";
    DataTableStyle line_options; line_options.accessible_label="Recorded line materials";
    children.push_back(TreeTableElement(key+"/sources",state_->sources(),source_options).accessibility(source_base));
    children.push_back(DataTableElement(key+"/lines",state_->lines(),line_options).accessibility(line_base));
    children.push_back(DataTableElement(key+"/properties",state_->properties(),property_style("Material properties")).accessibility(properties_base));
    children.push_back(DataTableElement(key+"/issues",state_->issues(),property_style("Material issues")).accessibility(issues_base));
    children.push_back(DataTableElement(key+"/session",state_->session_properties(),property_style("Owned debug session")).accessibility(session_base));
    children.push_back(TextEditorElement(key+"/output",state_->session_output(),"Owned program output").accessibility(output_base));
    children.push_back(NavigableTextEditorElement(key+"/source-editor",state_->source_find(),state_->source_navigation(),
        key+"/preview","Loaded source").accessibility(preview_base));
    auto content=[children=std::move(children)](const Element& element)->std::optional<ElementAccessibilityMetadata> {
        for(const auto& lookup:children) if(auto item=lookup(element)) return item;
        return {};
    };
    auto dock=DockWorkbenchElement(key+"/dock",state_->dock()).accessibility(dock_base,std::move(content));
    auto location=BreadcrumbElement(key+"/location",state_->location()).accessibility(location_base);
    auto menus=MenuBarElement(key+"/menus",state_->menus()).accessibility(menu_base);
    auto palette=state_->palette().accessibility_lookup(key+"/palette",palette_base);
    auto toasts=ToastStackElement(key+"/notifications",state_->notifications()).accessibility(toast_base);
    std::unordered_map<std::string,ElementAccessibilityMetadata> metadata;
    const auto add=[&](std::string id,std::uint64_t number,AccessibilityRole role,std::string label,bool focusable=false) {
        ElementAccessibilityMetadata item;
        item.id=number; item.role=role; item.label=std::move(label); item.focusable=focusable;
        metadata.emplace(std::move(id),std::move(item));
    };
    add(key,root_base,AccessibilityRole::Group,"CXDBG "+state_->title());
    add(key+"/commands",root_base+1,AccessibilityRole::Group,"Material commands");
    add(key+"/clear",root_base+2,AccessibilityRole::Button,"Show all sources",true);
    add(key+"/clear-label",root_base+3,AccessibilityRole::Label,"All sources");
    add(key+"/show-source",root_base+4,AccessibilityRole::Button,"Show loaded source",true);
    add(key+"/show-source-label",root_base+5,AccessibilityRole::Label,"Show loaded source");
    add(key+"/status",root_base+6,AccessibilityRole::Label,state_->status());
    add(key+"/commands-open",root_base+7,AccessibilityRole::Button,"Open commands",true);
    add(key+"/commands-open-label",root_base+8,AccessibilityRole::Label,"Commands");
    add(key+"/debug-controls",root_base+9,AccessibilityRole::Group,"Owned program controls");
    const char* debug_ids[]={"debug-start","debug-pause","debug-continue","debug-stop"};
    const char* debug_labels[]={"Start owned program","Pause owned program","Continue owned program","Stop owned program"};
    for(std::size_t index=0;index<4;++index) {
        add(key+"/"+debug_ids[index],root_base+10+index*2,AccessibilityRole::Button,debug_labels[index],true);
        add(key+"/"+debug_ids[index]+"-label",root_base+11+index*2,AccessibilityRole::Label,debug_labels[index]);
    }
    add(key+"/debug-state",root_base+18,AccessibilityRole::Label,state_->debug_session()->status());
    add(key+"/debug-step",root_base+19,AccessibilityRole::Button,"Step one instruction",true);
    add(key+"/debug-step-label",root_base+20,AccessibilityRole::Label,"Step one instruction");
    return [metadata=std::move(metadata),dock=std::move(dock),location=std::move(location),menus=std::move(menus),palette=std::move(palette),toasts=std::move(toasts)]
        (const Element& element)->std::optional<ElementAccessibilityMetadata> {
        const auto found=metadata.find(element.id()); if(found!=metadata.end()) return found->second;
        if(auto item=dock(element)) return item;
        if(auto item=location(element)) return item;
        if(auto item=menus(element)) return item;
        if(auto item=palette(element)) return item;
        return toasts(element);
    };
}
std::optional<Action> Workbench::accessibility_action(std::string_view name,const AccessibilityAction& action) const {
    if(auto selected=state_->palette().accessibility_action(name,action)) return selected;
    if(auto selected=split_view_accessibility_action(name,action)) return selected;
    if(auto selected=text_find_accessibility_action(name,action)) return selected;
    if(auto selected=go_to_line_accessibility_action(name,action)) return selected;
    return text_editor_accessibility_action(name,action);
}
std::vector<KeyBinding> key_bindings() {
    return {{"ctrl-backspace",Action::of(gpui_material_view::ClearFilter{}),"cxdbg-workbench"},
            {"ctrl-enter",Action::of(ShowSource{}),"cxdbg-workbench"},
            {"alt-space",Action::of(MenuBarOpen{1,{}}),"cxdbg-workbench",false},
            {"ctrl-space",Action::of(gpui_material_view::ToggleCommands{}),"cxdbg-workbench",false},
            {"ctrl-f",Action::of(FindOpen{}),"cxdbg-workbench",false},
            {"ctrl-g",Action::of(GoToLineOpen{}),"cxdbg-workbench",false},
            {"ctrl-c",Action::of(CopyRecordedLine{}),"cxdbg-recorded-lines",false},
            {"ctrl-shift-c",Action::of(CopyRecordedLocation{}),"cxdbg-recorded-lines",false},
            {"f5",Action::of(ContinueOrStartDebugSession{}),"cxdbg-workbench",false},
            {"f6",Action::of(PauseDebugSession{}),"cxdbg-workbench",false},
            {"shift-f6",Action::of(StepDebugSession{}),"cxdbg-workbench",false},
            {"shift-f5",Action::of(StopDebugSession{}),"cxdbg-workbench",false},
            {"alt-down",Action::of(FindNext{}),"TextEditorFind"},
            {"alt-up",Action::of(FindNext{true}),"TextEditorFind"}};
}

} // namespace cx::debug::gpui_workbench
