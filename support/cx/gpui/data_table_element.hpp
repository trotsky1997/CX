#pragma once

#include "data_table.hpp"
#include "view_context.hpp"
#include "element_accessibility.hpp"

#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace cx::gpui {

struct DataTableSortOrder { std::size_t column{}; bool ascending{true}; };
struct DataTableChanged {
    enum class Kind { selection, sort, scroll, rows, columns, viewport };
    Kind kind{};
    std::optional<std::uint64_t> previous,selected;
    std::optional<std::size_t> column;
};
struct DataTableSelectRow {
    static constexpr std::string_view action_name="gpui.table.select";
    std::optional<std::uint64_t> id;
};
struct DataTableSort {
    static constexpr std::string_view action_name="gpui.table.sort";
    std::size_t column{};
    bool ascending{true};
};
struct DataTableMoveSelection {
    static constexpr std::string_view action_name="gpui.table.move";
    int delta{1};
};

[[nodiscard]] inline std::string data_table_row_id(std::string_view key,std::uint64_t id) {
    return std::string(key)+"/row/"+std::to_string(id);
}
[[nodiscard]] inline std::string data_table_header_id(std::string_view key,std::size_t column) {
    return std::string(key)+"/column/"+std::to_string(column);
}

// UI-thread-owned model. Duplicate input IDs are rejected before modifying the
// existing model, and every accepted row is normalized by DataTableModel.
class DataTableState {
public:
    using Observer=std::function<void(const DataTableChanged&)>;
    DataTableState(std::vector<DataTableColumn> columns={},std::vector<DataTableRow> rows={},
                   float row_height=24,float viewport_height=240,std::size_t overscan=1)
        :model_(std::move(columns),require_rows(std::move(rows)),require_row_height(row_height),
                viewport_height,overscan) {}
    [[nodiscard]] const DataTableModel& model() const noexcept { return model_; }
    [[nodiscard]] std::optional<DataTableSortOrder> sort_order() const noexcept { return sort_; }
    [[nodiscard]] std::uint64_t revision() const noexcept { return revision_; }
    bool set_rows(std::vector<DataTableRow> rows) {
        if(!unique_rows(rows)) return false;
        const auto previous=model_.selected_id();
        if(!model_.set_rows(std::move(rows))) return false;
        if(sort_) (void)model_.sort_by_column(sort_->column,sort_->ascending);
        reveal_selection();
        changed(DataTableChanged::Kind::rows,previous);
        return true;
    }
    bool select(std::optional<std::uint64_t> id) {
        const auto previous=model_.selected_id();
        const auto offset=model_.scroll_offset();
        if(!model_.select(id)) return false;
        reveal_selection();
        if(previous!=model_.selected_id() || offset!=model_.scroll_offset())
            changed(DataTableChanged::Kind::selection,previous);
        return true;
    }
    bool move(int delta) {
        const auto& rows=model_.rows();
        if(rows.empty()) return false;
        const auto selected=model_.selected_index();
        std::size_t index=selected.value_or(delta<0?rows.size()-1:0);
        if(selected) {
            if(delta<0) {
                const auto amount=static_cast<std::size_t>(-static_cast<long long>(delta));
                index=amount>index?0:index-amount;
            } else {
                const auto amount=static_cast<std::size_t>(delta);
                index=amount>=rows.size()-index?rows.size()-1:index+amount;
            }
        }
        return select(rows[index].id);
    }
    bool first() { return !model_.rows().empty() && select(model_.rows().front().id); }
    bool last() { return !model_.rows().empty() && select(model_.rows().back().id); }
    bool sort(std::size_t column,bool ascending=true) {
        const auto previous=model_.selected_id();
        if(!model_.sort_by_column(column,ascending)) return false;
        sort_=DataTableSortOrder{column,ascending};
        reveal_selection();
        changed(DataTableChanged::Kind::sort,previous,column);
        return true;
    }
    bool toggle_sort(std::size_t column) {
        return sort(column,!sort_ || sort_->column!=column || !sort_->ascending);
    }
    bool resize_column(std::size_t column,float width) {
        if(column>=model_.columns().size()) return false;
        const auto previous=model_.columns()[column].width;
        if(!model_.resize_column(column,width)) return false;
        if(previous!=model_.columns()[column].width)
            changed(DataTableChanged::Kind::columns,model_.selected_id(),column);
        return true;
    }
    bool scroll_to(float offset) {
        if(!std::isfinite(offset)) return false;
        const auto previous=model_.scroll_offset();
        model_.set_scroll_offset(offset);
        if(previous==model_.scroll_offset()) return false;
        changed(DataTableChanged::Kind::scroll,model_.selected_id());
        return true;
    }
    bool scroll_by(float delta) {
        if(!std::isfinite(delta)) return false;
        const auto next=std::clamp(static_cast<double>(model_.scroll_offset())+delta,
                                 0.0,static_cast<double>(VirtualListModel::max_dimension));
        return scroll_to(static_cast<float>(next));
    }
    bool set_viewport_height(float height) {
        const auto previous=model_.viewport_height();
        model_.set_viewport_height(height);
        if(previous==model_.viewport_height()) return false;
        reveal_selection();
        changed(DataTableChanged::Kind::viewport,model_.selected_id());
        return true;
    }
    void on_changed(Observer listener) { observer_=std::move(listener); }
    void on_repaint(std::function<void()> listener) { repaint_=std::move(listener); }
private:
    static bool unique_rows(const std::vector<DataTableRow>& rows) {
        std::unordered_set<std::uint64_t> ids;
        for(const auto& row:rows) if(!ids.insert(row.id).second) return false;
        return true;
    }
    static std::vector<DataTableRow> require_rows(std::vector<DataTableRow> rows) {
        if(!unique_rows(rows)) throw std::invalid_argument("data table row IDs must be unique");
        return rows;
    }
    static float require_row_height(float value) {
        if(!std::isfinite(value) || value<=0 || value>VirtualListModel::max_dimension)
            throw std::invalid_argument("data table row height must be finite and positive");
        return value;
    }
    void reveal_selection() {
        if(const auto index=model_.selected_index()) (void)model_.ensure_visible(*index);
    }
    void changed(DataTableChanged::Kind kind,std::optional<std::uint64_t> previous,
                 std::optional<std::size_t> column={}) {
        if(++revision_==0) ++revision_;
        const DataTableChanged event{kind,previous,model_.selected_id(),column};
        const auto observer=observer_;
        const auto repaint=repaint_;
        if(observer) observer(event);
        if(repaint) repaint();
    }
    DataTableModel model_;
    std::optional<DataTableSortOrder> sort_;
    std::uint64_t revision_{1};
    Observer observer_;
    std::function<void()> repaint_;
};

struct DataTableStyle {
    float header_height{32};
    float cell_padding{6};
    float font_size{14};
    Color header{rgb(0x293342)};
    Color background{rgb(0x171c24)};
    Color alternate{rgb(0x1d242e)};
    Color selected{rgb(0x304f75)};
    Color foreground{rgb(0xf0f3f7)};
    Color grid{rgb(0x3b4554)};
    Color hover{rgb(0x314052)};
    Color focus{rgb(0x8bbcff)};
    std::string empty_text{"No rows"};
    std::string accessible_label{"Data table"};
    bool sort_columns{true};
};

class DataTableAccessibilityIds {
public:
    DataTableAccessibilityIds(std::uint64_t base,std::size_t columns):base_(base),columns_(columns) {
        if(!base || columns>(std::numeric_limits<std::uint64_t>::max()-8)/2)
            throw std::invalid_argument("data table accessibility IDs require available space");
        const auto reserved=8+2*static_cast<std::uint64_t>(columns);
        if(base>std::numeric_limits<std::uint64_t>::max()-reserved)
            throw std::overflow_error("data table accessibility ID space exhausted");
        row_base_=base+reserved; stride_=1+2*static_cast<std::uint64_t>(columns);
    }
    [[nodiscard]] std::uint64_t root() const noexcept { return base_; }
    [[nodiscard]] std::uint64_t header() const noexcept { return base_+1; }
    [[nodiscard]] std::uint64_t header_row() const noexcept { return base_+2; }
    [[nodiscard]] std::uint64_t viewport() const noexcept { return base_+3; }
    [[nodiscard]] std::uint64_t rows() const noexcept { return base_+4; }
    [[nodiscard]] std::uint64_t empty() const noexcept { return base_+5; }
    [[nodiscard]] std::uint64_t empty_label() const noexcept { return base_+6; }
    [[nodiscard]] std::uint64_t table() const noexcept { return base_+7; }
    [[nodiscard]] std::uint64_t column(std::size_t index) const { return header_part(index,0); }
    [[nodiscard]] std::uint64_t column_label(std::size_t index) const { return header_part(index,1); }
    [[nodiscard]] std::uint64_t row(std::uint64_t id) const { return row_part(id,0); }
    [[nodiscard]] std::uint64_t cell(std::uint64_t id,std::size_t column) const {
        require_column(column); return row_part(id,1+2*column);
    }
    [[nodiscard]] std::uint64_t cell_label(std::uint64_t id,std::size_t column) const {
        require_column(column); return row_part(id,2+2*column);
    }
private:
    void require_column(std::size_t index) const {
        if(index>=columns_) throw std::out_of_range("data table accessibility column is absent");
    }
    std::uint64_t header_part(std::size_t column,std::uint64_t offset) const {
        require_column(column); return base_+8+2*column+offset;
    }
    std::uint64_t row_part(std::uint64_t id,std::uint64_t offset) const {
        const auto remaining=std::numeric_limits<std::uint64_t>::max()-row_base_;
        if(offset>remaining || id>(remaining-offset)/stride_)
            throw std::overflow_error("data table row accessibility ID space exhausted");
        return row_base_+id*stride_+offset;
    }
    std::uint64_t base_,row_base_,stride_;
    std::size_t columns_;
};

[[nodiscard]] inline ElementAccessibilityMetadataLookup data_table_accessibility(
    std::string key,const DataTableState& state,std::uint64_t base,std::string label="Data table",bool sortable=true) {
    const auto& model=state.model();
    const DataTableAccessibilityIds ids(base,model.columns().size());
    std::unordered_map<std::string,ElementAccessibilityMetadata> metadata;
    const auto add=[&](std::string key,std::uint64_t id,AccessibilityRole role,std::string label,
                       bool focusable=false,bool selected=false,std::string value={}) {
        ElementAccessibilityMetadata info;
        info.id=id; info.role=role; info.label=std::move(label); info.value=std::move(value);
        info.focusable=focusable; info.selected=selected;
        metadata.emplace(std::move(key),std::move(info));
    };
    add(key,ids.root(),AccessibilityRole::Group,label,true);
    add(key+"/table",ids.table(),AccessibilityRole::Table,label);
    add(key+"/header",ids.header(),AccessibilityRole::Group,"Column headers");
    add(key+"/header-row",ids.header_row(),AccessibilityRole::Group,"Column headers");
    add(key+"/viewport",ids.viewport(),AccessibilityRole::Group,"Table rows");
    add(key+"/rows",ids.rows(),AccessibilityRole::Group,"Visible rows");
    add(key+"/empty",ids.empty(),AccessibilityRole::Group,"Empty table");
    add(key+"/empty-label",ids.empty_label(),AccessibilityRole::Label,"");
    for(std::size_t column=0;column<model.columns().size();++column) {
        const auto header=data_table_header_id(key,column);
        const auto sort=state.sort_order();
        const auto direction=sort && sort->column==column?(sort->ascending?"ascending":"descending"):"";
        add(header,ids.column(column),AccessibilityRole::ColumnHeader,model.columns()[column].title,sortable,false,direction);
        add(header+"/label",ids.column_label(column),AccessibilityRole::Label,model.columns()[column].title);
    }
    const auto visible=model.visible_range();
    for(auto row=visible.first;row<visible.last;++row) {
        const auto& value=model.rows()[row];
        const auto row_key=data_table_row_id(key,value.id);
        add(row_key,ids.row(value.id),AccessibilityRole::Row,
            "Row "+std::to_string(row+1),true,model.selected_id()==value.id);
        for(std::size_t column=0;column<model.columns().size();++column) {
            const auto cell=row_key+"/cell/"+std::to_string(column);
            add(cell,ids.cell(value.id,column),AccessibilityRole::Cell,model.columns()[column].title,
                false,false,value.cells[column]);
            add(cell+"/label",ids.cell_label(value.id,column),AccessibilityRole::Label,value.cells[column]);
        }
    }
    return [metadata=std::move(metadata)](const Element& element)->std::optional<ElementAccessibilityMetadata> {
        const auto found=metadata.find(element.id());
        return found==metadata.end()?std::nullopt:std::optional<ElementAccessibilityMetadata>{found->second};
    };
}

class DataTableElement : public Styled<DataTableElement> {
public:
    using ChangeListener=std::function<void(const DataTableChanged&,EventContext&)>;
    DataTableElement(std::string key,std::shared_ptr<DataTableState> state,DataTableStyle options={})
        :key_(std::move(key)),state_(std::move(state)),options_(std::move(options)) {
        if(key_.empty() || !state_) throw std::invalid_argument("data table requires a key and owned state");
        if(!std::isfinite(options_.header_height) || options_.header_height<=0 ||
           !std::isfinite(options_.font_size) || options_.font_size<=0 ||
           !std::isfinite(options_.cell_padding) || options_.cell_padding<0)
            throw std::invalid_argument("data table style dimensions are invalid");
        style_.width=percent(100); style_.height=percent(100);
    }
    DataTableElement& on_changed(ChangeListener listener) { listener_=std::move(listener); return *this; }
    DataTableElement& cell_content(std::function<std::optional<Element>(const DataTableRow&,std::size_t)> content) {
        cell_=std::move(content); return *this;
    }
    [[nodiscard]] Element render() const {
        const auto state=state_;
        const auto listener=listener_;
        const auto operate=[state,listener](auto function,DataTableChanged::Kind kind,
                                           EventContext& context,std::optional<std::size_t> column={}) {
            const auto revision=state->revision();
            const auto previous=state->model().selected_id();
            if(!function()) return false;
            if(revision!=state->revision() && listener)
                listener(DataTableChanged{kind,previous,state->model().selected_id(),column},context);
            return true;
        };
        const auto& model=state->model();
        auto root=div().id(key_).style(style_).flex_col().focusable().key_context("DataTable")
            .text_size(options_.font_size).text_color(options_.foreground).bg(options_.background);
        auto table=div().id(key_+"/table").size_full().flex_col();
        root.on_action<DataTableSelectRow>([state,operate](const DataTableSelectRow& action,EventContext& context) {
            if(!operate([&] { return state->select(action.id); },DataTableChanged::Kind::selection,context))
                context.propagate();
        });
        root.on_action<DataTableSort>([state,operate,allowed=options_.sort_columns](const DataTableSort& action,EventContext& context) {
            if(!allowed || !operate([&] { return state->sort(action.column,action.ascending); },
                        DataTableChanged::Kind::sort,context,action.column)) context.propagate();
        });
        root.on_action<DataTableMoveSelection>([state,operate](const DataTableMoveSelection& action,EventContext& context) {
            if(!operate([&] { return state->move(action.delta); },DataTableChanged::Kind::selection,context))
                context.propagate();
        });
        root.on_input([state,operate](const InputEvent& event,EventContext& context) {
            if(const auto* pointer=std::get_if<PointerEvent>(&event)) {
                if(pointer->kind==PointerEvent::Kind::wheel &&
                   operate([&] { return state->scroll_by(pointer->wheel_y); },
                           DataTableChanged::Kind::scroll,context)) {
                    context.prevent_default(); context.stop_propagation();
                }
                return;
            }
            const auto* key=std::get_if<KeyEvent>(&event);
            if(!key || !key->pressed || key->modifiers) return;
            bool handled=false;
            switch(key->key) {
            case Key::up: handled=operate([&] { return state->move(-1); },DataTableChanged::Kind::selection,context); break;
            case Key::down: handled=operate([&] { return state->move(1); },DataTableChanged::Kind::selection,context); break;
            case Key::home: handled=operate([&] { return state->first(); },DataTableChanged::Kind::selection,context); break;
            case Key::end: handled=operate([&] { return state->last(); },DataTableChanged::Kind::selection,context); break;
            case Key::escape: handled=operate([&] { return state->select(std::nullopt); },DataTableChanged::Kind::selection,context); break;
            default: return;
            }
            if(handled) { context.prevent_default(); context.stop_propagation(); }
        });
        auto header=div().id(key_+"/header").w_full().h(options_.header_height).shrink(0).bg(options_.header);
        auto header_row=div().id(key_+"/header-row").w(model.total_width()).h_full().flex_row().shrink(0);
        for(std::size_t column=0;column<model.columns().size();++column) {
            const auto& definition=model.columns()[column];
            auto title=definition.title;
            if(const auto order=state->sort_order();order && order->column==column)
                title+=order->ascending?" \u25b2":" \u25bc";
            const auto id=data_table_header_id(key_,column);
            auto cell=div().id(id).w(definition.width).h_full().shrink(0).flex_row().items_center()
                .px(options_.cell_padding).border(1,options_.grid).hover(PaintStyle{}.bg(options_.hover))
                .focused_style(PaintStyle{}.border_color(options_.focus))
                .child(text(std::move(title)).id(id+"/label"));
            if(options_.sort_columns) cell.on_click([state,operate,column](const ClickEvent& event,EventContext& context) {
                    if(event.button==MouseButton::left &&
                       operate([&] { return state->toggle_sort(column); },DataTableChanged::Kind::sort,context,column)) {
                        context.prevent_default(); context.stop_propagation();
                    }
                });
            header_row.child(std::move(cell));
        }
        header.child(std::move(header_row)); table.child(std::move(header));
        // The layout supplies the real body height. A changed height notifies
        // the normal View for a subsequent frame with the new virtual range.
        auto viewport=Element::custom([](Size) { return Size{}; },
            [state,operate](Scene&,Rect bounds) {
                EventContext context;
                (void)operate([&] { return state->set_viewport_height(bounds.height); },
                              DataTableChanged::Kind::viewport,context);
                return true;
            });
        viewport.id(key_+"/viewport").w_full().h(0).grow().shrink(1).flex_col();
        if(model.rows().empty()) {
            viewport.child(div().id(key_+"/empty").w_full().h(model.row_height())
                .child(text(options_.empty_text).id(key_+"/empty-label")));
        } else {
            const auto visible=model.visible_range();
            const auto height=static_cast<float>(visible.last-visible.first)*model.row_height();
            const auto top=static_cast<float>(visible.first)*model.row_height()-model.scroll_offset();
            auto rows=div().id(key_+"/rows").w(model.total_width()).h(height).shrink(0).flex_col().translate(0,top);
            for(auto index=visible.first;index<visible.last;++index) {
                const auto& value=model.rows()[index];
                const auto row_id=data_table_row_id(key_,value.id);
                auto row=div().id(row_id).w(model.total_width()).h(model.row_height()).shrink(0).flex_row()
                    .bg(model.selected_id()==value.id?options_.selected:(index%2?options_.alternate:options_.background))
                    .hover(PaintStyle{}.bg(options_.hover)).focused_style(PaintStyle{}.bg(options_.selected))
                    .on_click([state,operate,id=value.id](const ClickEvent& event,EventContext& context) {
                        if(event.button==MouseButton::left &&
                           operate([&] { return state->select(id); },DataTableChanged::Kind::selection,context)) {
                            context.prevent_default(); context.stop_propagation();
                        }
                    });
                for(std::size_t column=0;column<model.columns().size();++column) {
                    const auto cell_id=row_id+"/cell/"+std::to_string(column);
                    auto cell=div().id(cell_id).w(model.columns()[column].width).h_full().shrink(0)
                        .flex_row().items_center().px(options_.cell_padding).border(1,options_.grid);
                    auto content=cell_?cell_(value,column):std::optional<Element>{};
                    cell.child(content?std::move(*content):text(value.cells[column]).id(cell_id+"/label"));
                    row.child(std::move(cell));
                }
                rows.child(std::move(row));
            }
            viewport.child(std::move(rows));
        }
        table.child(std::move(viewport));
        root.child(std::move(table));
        return root;
    }
    [[nodiscard]] ElementAccessibilityMetadataLookup accessibility(std::uint64_t base) const {
        return data_table_accessibility(key_,*state_,base,options_.accessible_label,options_.sort_columns);
    }
private:
    std::string key_;
    std::shared_ptr<DataTableState> state_;
    DataTableStyle options_;
    ChangeListener listener_;
    std::function<std::optional<Element>(const DataTableRow&,std::size_t)> cell_;
};

[[nodiscard]] inline Element data_table_element(std::string key,std::shared_ptr<DataTableState> state,
                                                 DataTableStyle options={}) {
    return DataTableElement(std::move(key),std::move(state),std::move(options)).render();
}

class DataTableView : public Styled<DataTableView> {
public:
    DataTableView(std::string key,std::shared_ptr<DataTableState> state,DataTableStyle options={})
        :key_(std::move(key)),state_(std::move(state)),options_(std::move(options)) {
        (void)DataTableElement(key_,state_,options_);
        style_.width=percent(100); style_.height=percent(100);
    }
    [[nodiscard]] const std::shared_ptr<DataTableState>& state() const noexcept { return state_; }
    [[nodiscard]] const std::string& key() const noexcept { return key_; }
    [[nodiscard]] Element render(Context<DataTableView>& context) {
        auto component=DataTableElement(key_,state_,options_);
        component.style(style_);
        component.on_changed(context.listener(
            [](DataTableView& self,const DataTableChanged& event,Context<DataTableView>& cx) {
                if(event.kind==DataTableChanged::Kind::selection)
                    cx.request_focus(event.selected?data_table_row_id(self.key_,*event.selected):self.key_);
                else if(event.kind==DataTableChanged::Kind::scroll) cx.request_focus(self.key_);
                cx.notify();
            }));
        return component.render();
    }
    [[nodiscard]] ElementAccessibilityMetadataLookup accessibility(std::uint64_t base) const {
        return data_table_accessibility(key_,*state_,base,options_.accessible_label,options_.sort_columns);
    }
private:
    std::string key_;
    std::shared_ptr<DataTableState> state_;
    DataTableStyle options_;
};

} // namespace cx::gpui
