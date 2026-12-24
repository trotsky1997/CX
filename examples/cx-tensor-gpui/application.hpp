// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "projection.hpp"
#include <cx/tensor/model_tensor_metadata.hpp>
#include <cx/gpui/data_table_element.hpp>
#include <cx/gpui/table_filter_sort.hpp>
#include <cx/gpui/text_editor_element.hpp>
#include <cx/gpui/text_document_edits.hpp>
#include <cx/gpui/asset_manifest.hpp>
#include <cx/gpui/variable_row_list.hpp>
#include <cx/gpui/logging.hpp>
#include <cx/gpui/logging_view.hpp>
#include <cx/logging/ring_sink.hpp>
#include <charconv>
#include <cmath>
#include <expected>
#include <stop_token>
#include <algorithm>
#include <type_traits>

namespace cx_tensor_gpui_example {
namespace ui=cx::gpui;
inline constexpr std::string_view initial_matrix="-4 -2 0\n1 2 4\n-1 0.5 3\n-3 -0.5 1.5";
struct ActivationSnapshot {
    std::vector<ui::DataTableColumn> columns;
    std::vector<ui::DataTableRow> rows;
    std::string input_metadata,output_metadata;
    ActivationOp operation=ActivationOp::sigmoid;
};

// This worker returns only owning strings and row records, never TensorView.
inline std::expected<ActivationSnapshot,std::string> compute_activation(
    std::string_view matrix,ActivationOp operation,std::stop_token stop={}) {
    if(matrix.size()>65536) return std::unexpected("Input is limited to 64 KiB");
    std::vector<float> values;
    std::size_t row_count=0,column_count=0,start=0;
    while(start<=matrix.size()) {
        if(stop.stop_requested()) return std::unexpected("Computation cancelled");
        auto end=matrix.find('\n',start); if(end==matrix.npos) end=matrix.size();
        const auto line=matrix.substr(start,end-start);
        std::size_t cursor=0,columns=0;
        while(cursor<line.size()) {
            while(cursor<line.size() && (line[cursor]==' ' || line[cursor]=='\t' || line[cursor]=='\r')) ++cursor;
            if(cursor==line.size()) break;
            auto last=cursor;
            while(last<line.size() && line[last]!=' ' && line[last]!='\t' && line[last]!='\r') ++last;
            float value{};
            const auto parsed=std::from_chars(line.data()+cursor,line.data()+last,value);
            if(parsed.ec!=std::errc{} || parsed.ptr!=line.data()+last || !std::isfinite(value))
                return std::unexpected("Expected a finite F32 number on row "+std::to_string(row_count+1));
            if(++columns>16) return std::unexpected("At most 16 columns are supported");
            values.push_back(value); cursor=last;
        }
        if(columns) {
            if(!column_count) column_count=columns;
            if(columns!=column_count) return std::unexpected("All nonempty rows must have the same column count");
            if(++row_count>256) return std::unexpected("At most 256 rows are supported");
        }
        if(end==matrix.size()) break;
        start=end+1;
    }
    if(!row_count) return std::unexpected("Enter a nonempty matrix");
    auto allocated=cx::tensor::Tensor::allocate(cx::tensor::DType::f32,{row_count,column_count});
    if(!allocated) return std::unexpected("Allocating the CPU input tensor failed");
    auto input=std::move(*allocated);
    for(std::size_t r=0;r<row_count;++r) for(std::size_t c=0;c<column_count;++c) {
        const std::array<std::size_t,2> index{r,c};
        if(!cx::tensor::write_f32(input.view(),index,values[r*column_count+c]))
            return std::unexpected("Writing the CPU input tensor failed");
    }
    if(stop.stop_requested()) return std::unexpected("Computation cancelled");
    const auto& readable=input;
    auto activated=cx::tensor::activate(readable.view(),operation);
    if(!activated) return std::unexpected("CPU "+std::string(activation_name(operation))+" failed");
    if(stop.stop_requested()) return std::unexpected("Computation cancelled");
    const auto& output=*activated;
    auto input_meta=cx::tensor::model_tensor_metadata(readable,{},"input");
    auto output_meta=cx::tensor::model_tensor_metadata(output,{},activation_name(operation));
    if(!input_meta || !output_meta) return std::unexpected("Tensor metadata projection failed");
    auto input_json=cx::tensor::encode_model_tensor_metadata_json(*input_meta);
    auto output_json=cx::tensor::encode_model_tensor_metadata_json(*output_meta);
    if(!input_json || !output_json) return std::unexpected("Tensor metadata JSON encoding failed");
    return ActivationSnapshot{ActivationTable::make_columns(column_count,operation),
        ActivationTable::make_rows(readable.view(),output.view(),row_count,column_count),
        std::move(*input_json),std::move(*output_json),operation};
}

inline std::expected<ActivationSnapshot,std::string> compute_activation(
    std::string_view matrix,std::stop_token stop={}) {
    return compute_activation(matrix,ActivationOp::sigmoid,stop);
}

struct WireEdit {
    std::size_t begin{},end{}; std::string new_text;
    static constexpr auto cx_fields() {
        return cx::model::fields(cx::model::field<&WireEdit::begin>("begin"),
            cx::model::field<&WireEdit::end>("end"),cx::model::field<&WireEdit::new_text>("newText"));
    }
};
struct EditNotification {
    std::string kind; std::uint64_t version{}; std::vector<WireEdit> edits;
    static constexpr auto cx_fields() {
        return cx::model::fields(cx::model::field<&EditNotification::kind>("kind"),
            cx::model::field<&EditNotification::version>("version"),
            cx::model::field<&EditNotification::edits>("edits"));
    }
};
inline std::expected<EditNotification,std::string> decode_notification(std::string_view bytes) {
    cx::model::options options; options.max_bytes=65536; options.max_items=128; options.max_depth=12;
    auto decoded=cx::model::validate_json<EditNotification>(bytes,options);
    if(!decoded) return std::unexpected("Notification must contain a bounded versioned edit object");
    if(decoded->kind!="cx.gpui.edits/1" || decoded->edits.empty() || decoded->edits.size()>128)
        return std::unexpected("Expected cx.gpui.edits/1 with 1..128 edits");
    return std::move(*decoded);
}

struct CycleActivation { static constexpr std::string_view action_name="tensor.cycle-activation"; };
struct Recompute { static constexpr std::string_view action_name="tensor.compute"; };
struct CancelCompute { static constexpr std::string_view action_name="tensor.cancel"; };
struct SortActivation { static constexpr std::string_view action_name="tensor.sort-activation"; };
struct ReceiveNotification { static constexpr std::string_view action_name="tensor.receive"; };
struct ApplyNotification { static constexpr std::string_view action_name="tensor.apply-edits"; };

class Workbench {
public:
    std::shared_ptr<ui::TextEditorState> source=std::make_shared<ui::TextEditorState>(50000,ui::TextEditorStyle{},65536);
    std::shared_ptr<ui::TextEditorState> metadata=std::make_shared<ui::TextEditorState>(50001,ui::TextEditorStyle{},65536);
    std::shared_ptr<ui::DataTableState> table=std::make_shared<ui::DataTableState>();
    std::unique_ptr<ui::TableFilterSortModel> table_projection;
    std::shared_ptr<ui::AssetManifest> assets;
    std::shared_ptr<cx::logging::RingSink> logs;
    ui::UiLog logger;
    ui::LoggingViewModel log_view;
    ui::VariableRowListModel log_rows{{},110,1};
    std::string status="Edit a matrix, then press Ctrl+Enter or Compute";
    std::string ipc_status="Local IPC is disabled; select an endpoint on the command line";
    std::optional<EditNotification> pending;
    std::uint64_t job_id{};
    bool busy{},ipc_enabled{},ipc_busy{};
    ActivationOp activation=ActivationOp::sigmoid;
    std::function<void(std::string,std::uint64_t,std::uint64_t,ActivationOp)> start;
    std::function<void()> cancel,receive;

    Workbench(std::shared_ptr<ui::AssetManifest> manifest,
              std::shared_ptr<cx::logging::RingSink> sink,
              std::shared_ptr<cx::logging::Logger> log)
        :assets(std::move(manifest)),logs(std::move(sink)),logger(std::move(log)),log_view(logs,128) {
        (void)source->set_text(std::string(initial_matrix)); (void)source->set_selection(0,0);
        (void)metadata->set_text("Tensor metadata appears after a successful computation");
        metadata->set_read_only(true);
    }
    void record(std::string_view operation,std::span<const cx::logging::Field> fields={}) {
        (void)logger.record(cx::logging::Level::info,operation,fields);
    }
    void cycle_activation() {
        if(busy) return;
        switch(activation) {
        case ActivationOp::sigmoid: activation=ActivationOp::silu; break;
        case ActivationOp::silu: activation=ActivationOp::gelu; break;
        case ActivationOp::gelu: activation=ActivationOp::tanh; break;
        case ActivationOp::tanh: activation=ActivationOp::relu; break;
        case ActivationOp::relu: activation=ActivationOp::sigmoid; break;
        }
        status=std::string(activation_title(activation))+" selected; press Compute";
    }
    std::string activation_label() const {
        return "Activation: "+std::string(activation_title(activation));
    }
    void begin() {
        if(busy || !start) return;
        if(source->composing()) { status="Commit the current input-method text before computing"; return; }
        busy=true; ++job_id; status="Computing CPU "+std::string(activation_name(activation));
        const std::array<cx::logging::Field,3> fields{{
            {"job",job_id},{"inputBytes",static_cast<std::uint64_t>(source->text().size())},
            {"activation",std::string(activation_name(activation))}}};
        record("tensor.compute.started",fields);
        start(source->text(),source->document_version(),job_id,activation);
    }
    void stop() {
        if(!busy) return;
        if(cancel) cancel();
        ++job_id; busy=false; status="Computation cancelled"; record("tensor.compute.cancelled");
    }
    bool complete(std::uint64_t id,std::uint64_t generation,
                  std::expected<ActivationSnapshot,std::string> result) {
        if(id!=job_id) return false;
        busy=false;
        if(generation!=source->document_version()) {
            status="Input changed while computing; last result retained"; record("tensor.compute.stale"); return false;
        }
        if(!result) { status=result.error(); record("tensor.compute.failed"); return false; }
        auto selected=table->model().selected_id();
        auto sort=table_projection?table_projection->sort():std::optional<ui::TableProjectionSort>{};
        auto next=std::make_unique<ui::TableFilterSortModel>(std::move(result->columns),std::move(result->rows),id,28,230,1);
        if(sort) (void)next->set_sort(sort);
        if(selected) (void)next->select(selected);
        table=next->table_state();
        table_projection=std::move(next);
        metadata->set_read_only(false);
        (void)metadata->set_text("Input:\n"+result->input_metadata+"\n\nOutput:\n"+result->output_metadata);
        metadata->set_read_only(true);
        status="CPU "+std::string(activation_name(result->operation))+" completed: "+std::to_string(table->model().rows().size())+" rows";
        const std::array<cx::logging::Field,2> fields{{
            {"rows",static_cast<std::uint64_t>(table->model().rows().size())},
            {"columns",static_cast<std::uint64_t>(table->model().columns().size())}}};
        record("tensor.compute.completed",fields); return true;
    }
    void sort_activation() {
        if(!table_projection || table->model().columns().size()<3)return;
        const auto current=table_projection->sort();
        const bool ascending=!current || !current->ascending;
        if(table_projection->set_sort(ui::TableProjectionSort{2,ui::TableComparison::real,ascending,true})) {
            status=ascending?"Output column sorted ascending":"Output column sorted descending";
            record("tensor.table.sorted");
        }
    }
    void accept(std::string_view bytes) {
        auto decoded=decode_notification(bytes);
        if(!decoded) { pending.reset(); ipc_status=decoded.error(); record("ipc.notification.rejected"); return; }
        pending=std::move(*decoded);
        ipc_status="Received "+std::to_string(pending->edits.size())+" edits for document version "+
            std::to_string(pending->version)+"; choose Apply to change the editor";
        record("ipc.notification.received");
    }
    bool apply_pending() {
        if(!pending) return false;
        if(pending->version!=source->document_version()) {
            ipc_status="Document version is stale; request edits for version "+std::to_string(source->document_version());
            record("ipc.edits.stale"); return false;
        }
        std::vector<ui::SourceEdit> edits;
        for(const auto& edit:pending->edits) edits.push_back({edit.begin,edit.end,edit.new_text});
        ui::DocumentEditOptions options; options.align_graphemes=true;
        auto applied=ui::apply_text_edits(*source,source->generation(),edits,options);
        if(!applied) { ipc_status=applied.error().message; record("ipc.edits.rejected"); return false; }
        pending.reset(); ipc_status="Edits applied as one undo transaction"; record("ipc.edits.applied"); return true;
    }
    ui::Element render(ui::Context<Workbench>& context) {
        using namespace ui;
        auto root=div().id("tensor").flex_col().w_full().h_full().p(12).gap(8).bg(rgb(0x19212b));
        root.on_action<CycleActivation>(context.listener([](Workbench& app,const CycleActivation&,Context<Workbench>& cx) { app.cycle_activation(); cx.notify(); cx.prevent_default(); }));
        root.on_action<Recompute>(context.listener([](Workbench& app,const Recompute&,Context<Workbench>& cx) { app.begin(); cx.notify(); cx.prevent_default(); }));
        root.on_action<CancelCompute>(context.listener([](Workbench& app,const CancelCompute&,Context<Workbench>& cx) { app.stop(); cx.notify(); cx.prevent_default(); }));
        root.on_action<ReceiveNotification>(context.listener([](Workbench& app,const ReceiveNotification&,Context<Workbench>& cx) {
            if(app.ipc_enabled && !app.ipc_busy && app.receive) { app.ipc_busy=true; app.ipc_status="Waiting for one local notification"; app.receive(); cx.notify(); }
            cx.prevent_default();
        }));
        root.on_action<ApplyNotification>(context.listener([](Workbench& app,const ApplyNotification&,Context<Workbench>& cx) { (void)app.apply_pending(); cx.notify(); cx.prevent_default(); }));
        auto header=div().id("tensor/header").flex_row().h(36).gap(12);
        header.child(OwnedImageElement("tensor/brand",*assets->scene_image("tensor","brand"),"Tensor workbench").w(32).h(32).render());
        header.child(text("CX Tensor workbench").id("tensor/title").grow());
        root.child(std::move(header));
        auto toolbar=div().id("tensor/tools").flex_row().h(32).gap(8);
        toolbar.child(button<CycleActivation>("activation",activation_label(),!busy,context));
        toolbar.child(button<Recompute>("compute","Compute",!busy,context));
        toolbar.child(button<CancelCompute>("cancel","Cancel",busy,context));
        toolbar.child(button<SortActivation>("sort","Sort output",table_projection!=nullptr,context));
        toolbar.child(button<ReceiveNotification>("receive","Receive local notification",ipc_enabled && !ipc_busy,context));
        toolbar.child(button<ApplyNotification>("apply","Apply received edits",pending.has_value(),context));
        root.child(std::move(toolbar));
        root.child(text(status).id("tensor/status").h(24));
        auto editors=div().id("tensor/editors").flex_row().h(175).gap(8);
        auto input=TextEditorElement("tensor/source",source,"F32 matrix input");
        input.on_changed(context.listener([](Workbench&,const TextEditorChanged&,Context<Workbench>& cx) { cx.notify(); }));
        input.on_error(context.listener([](Workbench& app,const TextEditorElement::ErrorEvent& error,Context<Workbench>& cx) { app.status=error.message; cx.notify(); }));
        editors.child(input.grow().w(0).render());
        auto meta=TextEditorElement("tensor/metadata",metadata,"Owning tensor metadata");
        meta.on_changed(context.listener([](Workbench&,const TextEditorChanged&,Context<Workbench>& cx) { cx.notify(); }));
        editors.child(meta.grow().w(0).render());
        root.child(std::move(editors));
        DataTableStyle projection_style; projection_style.sort_columns=false;
        auto results=DataTableElement("tensor/table",table,projection_style);
        results.on_changed(context.listener([](Workbench&,const DataTableChanged&,Context<Workbench>& cx) { cx.notify(); }));
        root.child(results.h(0).grow().render());
        root.child(text(ipc_status+" | document version "+std::to_string(source->document_version())).id("tensor/ipc-status").h(24));
        log_view.refresh();
        auto events=std::make_shared<std::vector<cx::logging::Event>>(log_view.rows());
        std::vector<VariableRow> rows;
        for(const auto& event:*events) rows.push_back({event.sequence,event.fields.empty()?24.0f:44.0f});
        (void)log_rows.set_rows(std::move(rows));
        root.child(variable_row_list(log_rows,110,[events](Scene& scene,Rect bounds,const VariableRow& row,bool selected) {
            const auto it=std::find_if(events->begin(),events->end(),[&](const auto& event) { return event.sequence==row.id; });
            if(it==events->end()) return true;
            bool ok=scene.rect({bounds,selected?rgb(0x304967):rgb(0x202b38),0});
            ok=scene.text({{bounds.x+6,bounds.y+4},it->category+": "+it->message,rgb(0xe1e7f0),13}) && ok;
            if(!it->fields.empty()) ok=scene.text({{bounds.x+6,bounds.y+23},"Structured fields: "+std::to_string(it->fields.size()),rgb(0xaebbd0),12}) && ok;
            return ok;
        },{},"tensor/log",[context](EventContext&) { context.notify(); }));
        return root;
    }
    ui::ElementAccessibilityMetadataLookup accessibility() const {
        auto input=ui::TextEditorElement("tensor/source",source,"F32 matrix input").accessibility(10000);
        auto meta=ui::TextEditorElement("tensor/metadata",metadata,"Tensor metadata").accessibility(11000);
        ui::DataTableStyle projection_style; projection_style.sort_columns=false;
        auto data=ui::DataTableElement("tensor/table",table,projection_style).accessibility(20000);
        const std::vector<std::pair<std::string,std::string>> own{
            {"tensor","Tensor workbench"},{"tensor/header","Heading"},{"tensor/brand","Tensor workbench"},
            {"tensor/title","CX Tensor workbench"},{"tensor/tools","Commands"},{"tensor/status",status},
            {"tensor/editors","Input and metadata"},{"tensor/ipc-status",ipc_status},{"tensor/log","Application event log"},
            {"tensor/activation",activation_label()},{"tensor/activation/label",activation_label()},
            {"tensor/compute","Compute"},{"tensor/compute/label","Compute"},
            {"tensor/cancel","Cancel"},{"tensor/cancel/label","Cancel"},
            {"tensor/sort","Sort output"},{"tensor/sort/label","Sort output"},
            {"tensor/receive","Receive local notification"},{"tensor/receive/label","Receive local notification"},
            {"tensor/apply","Apply received edits"},{"tensor/apply/label","Apply received edits"}};
        return [input,meta,data,own](const ui::Element& element)->std::optional<ui::ElementAccessibilityMetadata> {
            if(auto value=input(element)) return value;
            if(auto value=meta(element)) return value;
            if(auto value=data(element)) return value;
            for(std::size_t i=0;i<own.size();++i) if(own[i].first==element.id()) {
                ui::ElementAccessibilityMetadata value; value.id=100+i; value.label=own[i].second;
                value.role=ui::AccessibilityRole::Group;
                if(element.id()=="tensor") value.role=ui::AccessibilityRole::Window;
                else if(element.id()=="tensor/brand") value.role=ui::AccessibilityRole::Image;
                else if(element.id()=="tensor/log") { value.role=ui::AccessibilityRole::ListBox; value.focusable=true; value.value="Application event log"; }
                else if(element.id().ends_with("/label") || element.id()=="tensor/title" || element.id()=="tensor/status" || element.id()=="tensor/ipc-status")
                    value.role=ui::AccessibilityRole::Label;
                else if(element.id()=="tensor/activation" || element.id()=="tensor/compute" || element.id()=="tensor/cancel" || element.id()=="tensor/receive" || element.id()=="tensor/apply" || element.id()=="tensor/sort") {
                    value.role=ui::AccessibilityRole::Button; value.focusable=true;
                    value.activate_action=element.id()=="tensor/activation"?std::string(CycleActivation::action_name):
                        element.id()=="tensor/compute"?std::string(Recompute::action_name):
                        element.id()=="tensor/cancel"?std::string(CancelCompute::action_name):
                        element.id()=="tensor/receive"?std::string(ReceiveNotification::action_name):element.id()=="tensor/sort"?std::string(SortActivation::action_name):std::string(ApplyNotification::action_name);
                }
                return value;
            }
            return {};
        };
    }
private:
    template<class Command> static ui::Element button(std::string key,std::string label,bool enabled,
                                                     ui::Context<Workbench>& context) {
        auto element=ui::div().id("tensor/"+key).flex_row().px(8).h_full().bg(ui::rgb(0x344c66)).enabled(enabled).focusable();
        element.on_action<Command>(context.listener([](Workbench& app,const Command&,ui::Context<Workbench>& cx) {
            if constexpr(std::is_same_v<Command,Recompute>) app.begin();
            else if constexpr(std::is_same_v<Command,CancelCompute>) app.stop();
            else if constexpr(std::is_same_v<Command,CycleActivation>) app.cycle_activation();
            else if constexpr(std::is_same_v<Command,SortActivation>) app.sort_activation();
            else if constexpr(std::is_same_v<Command,ApplyNotification>) (void)app.apply_pending();
            else if(app.ipc_enabled && !app.ipc_busy && app.receive) { app.ipc_busy=true; app.ipc_status="Waiting for one local notification"; app.receive(); }
            cx.notify(); cx.prevent_default(); cx.stop_propagation();
        }));
        auto invoke=context.listener([](Workbench& app,const auto&,ui::Context<Workbench>& cx) {
            if constexpr(std::is_same_v<Command,Recompute>) app.begin();
            else if constexpr(std::is_same_v<Command,CancelCompute>) app.stop();
            else if constexpr(std::is_same_v<Command,CycleActivation>) app.cycle_activation();
            else if constexpr(std::is_same_v<Command,SortActivation>) app.sort_activation();
            else if constexpr(std::is_same_v<Command,ApplyNotification>) (void)app.apply_pending();
            else if(app.ipc_enabled && !app.ipc_busy && app.receive) { app.ipc_busy=true; app.ipc_status="Waiting for one local notification"; app.receive(); }
            cx.notify(); cx.prevent_default(); cx.stop_propagation();
        });
        element.on_click(invoke);
        element.on_input([invoke](const ui::InputEvent& event,ui::EventContext& routing) mutable {
            if(const auto* key=std::get_if<ui::KeyEvent>(&event); key && key->pressed &&
               (key->key==ui::Key::enter || key->key==ui::Key::space)) invoke(event,routing);
        });
        element.child(ui::text(std::move(label)).id("tensor/"+key+"/label"));
        return element;
    }
};
} // namespace cx_tensor_gpui_example
