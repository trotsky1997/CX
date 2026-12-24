#pragma once

#include "data_table_element.hpp"
#include "tree_model.hpp"

#include <unordered_set>

namespace cx::gpui {

struct TreeTableRow {
    TreeNodeId id{},parent{};
    std::vector<std::string> cells;
    bool expanded{true};
};
struct TreeTableChanged {
    enum class Kind { rows,selection,expansion,scroll,viewport,columns };
    Kind kind{};
    std::optional<TreeNodeId> previous,selected;
    std::optional<TreeNodeId> node;
};
struct TreeTableSelect {
    static constexpr std::string_view action_name="gpui.tree-table.select";
    std::optional<TreeNodeId> id;
};
struct TreeTableSetExpanded {
    static constexpr std::string_view action_name="gpui.tree-table.expand";
    TreeNodeId id{};
    bool expanded{true};
};

[[nodiscard]] inline std::string tree_table_row_id(std::string_view key,TreeNodeId id) {
    return data_table_row_id(std::string(key)+"/grid",id);
}
[[nodiscard]] inline std::string tree_table_toggle_id(std::string_view key,TreeNodeId id) {
    return tree_table_row_id(key,id)+"/toggle";
}

// Single-root hierarchy and navigation are TreeModel's. DataTableState owns
// normalized columns and visible rows, and supplies the existing virtual list.
class TreeTableState {
public:
    static constexpr std::size_t capacity=4096;
    using Observer=std::function<void(const TreeTableChanged&)>;
    TreeTableState(std::vector<DataTableColumn> columns,std::vector<TreeTableRow> rows={},
                   float row_height=26,float viewport_height=240,std::size_t overscan=1)
        :table_(std::make_shared<DataTableState>(std::move(columns),std::vector<DataTableRow>{},
                                               row_height,viewport_height,overscan)) {
        if(table_->model().columns().empty()) throw std::invalid_argument("tree table requires a name column");
        std::string error;
        if(!set_rows(std::move(rows),error)) throw std::invalid_argument(error);
    }
    [[nodiscard]] const TreeModel& tree() const noexcept { return tree_; }
    [[nodiscard]] const DataTableState& table() const noexcept { return *table_; }
    [[nodiscard]] const std::vector<TreeTableRow>& rows() const noexcept { return rows_; }
    [[nodiscard]] const std::vector<TreeRow>& visible_rows() const noexcept { return visible_; }
    [[nodiscard]] std::uint64_t revision() const noexcept { return revision_; }
    [[nodiscard]] const TreeTableChanged& last_change() const noexcept { return event_; }
    bool set_rows(std::vector<TreeTableRow> rows,std::string& error) {
        error.clear();
        if(rows.size()>capacity) { error="tree table exceeds 4096 nodes"; return false; }
        TreeModel candidate(capacity);
        std::unordered_set<TreeNodeId> ids;
        for(auto& row:rows) {
            if(!row.id || !ids.insert(row.id).second) {
                error="tree table node IDs must be unique and nonzero"; return false;
            }
            row.cells.resize(table_->model().columns().size());
        }
        std::vector<TreeNodeId> parents;
        for(const auto& row:rows) if(!row.parent) {
            if(!candidate.add(row.id,0,row.cells.front())) {
                error="tree table requires a single root"; return false;
            }
            parents.push_back(row.id);
        }
        for(std::size_t index=0;index<parents.size();++index) {
            const auto parent=parents[index];
            for(const auto& row:rows) if(row.parent==parent) {
                if(!candidate.add(row.id,parent,row.cells.front())) {
                    error="tree table parent graph is invalid"; return false;
                }
                parents.push_back(row.id);
            }
        }
        if(candidate.size()!=rows.size()) {
            error="tree table contains a missing parent or parent cycle"; return false;
        }
        // Limit nesting before TreeModel's normal recursive visible traversal.
        for(const auto& row:rows) {
            auto parent=row.parent;
            std::size_t depth=0;
            while(parent) {
                if(++depth>256) { error="tree table nesting exceeds 256 levels"; return false; }
                const auto at=std::find_if(rows.begin(),rows.end(),[parent](const TreeTableRow& item) {
                    return item.id==parent;
                });
                if(at==rows.end()) { error="tree table parent is absent"; return false; }
                parent=at->parent;
            }
        }
        for(const auto& row:rows) if(!row.expanded) (void)candidate.collapse(row.id);
        const auto previous=tree_.selection();
        if(previous) (void)candidate.select(*previous);
        tree_=std::move(candidate); rows_=std::move(rows);
        refresh();
        emit({TreeTableChanged::Kind::rows,previous,tree_.selection(),{}});
        return true;
    }
    bool select(std::optional<TreeNodeId> id) {
        const auto previous=tree_.selection();
        if(id) { if(!tree_.select(*id)) return false; } else tree_.clear_selection();
        (void)table_->select(tree_.selection());
        if(previous!=tree_.selection()) emit({TreeTableChanged::Kind::selection,previous,tree_.selection(),{}});
        return true;
    }
    bool set_expanded(TreeNodeId id,bool expanded) {
        const auto at=std::find_if(rows_.begin(),rows_.end(),[id](const TreeTableRow& row) { return row.id==id; });
        if(at==rows_.end()) return false;
        if(at->expanded==expanded) return true;
        const auto previous=tree_.selection();
        if(!tree_.set_expanded(id,expanded)) return false;
        at->expanded=expanded; refresh();
        emit({TreeTableChanged::Kind::expansion,previous,tree_.selection(),id});
        return true;
    }
    bool toggle(TreeNodeId id) {
        const auto row=visible_row(id);
        if(!row || !row->has_children) return false;
        const auto expanded=!row->expanded;
        const auto previous=tree_.selection();
        (void)tree_.select(id);
        (void)tree_.set_expanded(id,expanded);
        for(auto& owned:rows_) if(owned.id==id) { owned.expanded=expanded; break; }
        refresh(); emit({TreeTableChanged::Kind::expansion,previous,tree_.selection(),id});
        return true;
    }
    bool navigate(TreeNavigation command) {
        const auto previous=tree_.selection();
        if(!tree_.navigate(command)) return false;
        // Preserve expansion flags in the owning row descriptors too.
        visible_=tree_.visible_rows();
        for(auto& owned:rows_) {
            const auto* visible=visible_row(owned.id);
            if(visible) owned.expanded=visible->expanded;
        }
        refresh();
        emit({command==TreeNavigation::left || command==TreeNavigation::right?
              TreeTableChanged::Kind::expansion:TreeTableChanged::Kind::selection,
              previous,tree_.selection(),tree_.selection()});
        return true;
    }
    bool resize_column(std::size_t column,float width) {
        const auto before=table_->revision();
        if(!table_->resize_column(column,width)) return false;
        if(before!=table_->revision())
            emit({TreeTableChanged::Kind::columns,tree_.selection(),tree_.selection(),{}});
        return true;
    }
    bool scroll_by(float pixels) {
        if(!table_->scroll_by(pixels)) return false;
        emit({TreeTableChanged::Kind::scroll,tree_.selection(),tree_.selection(),{}});
        return true;
    }
    void on_changed(Observer observer) { observer_=std::move(observer); }
    void on_repaint(std::function<void()> repaint) { repaint_=std::move(repaint); }
    [[nodiscard]] const TreeRow* visible_row(TreeNodeId id) const noexcept {
        const auto at=std::find_if(visible_.begin(),visible_.end(),[id](const TreeRow& row) { return row.id==id; });
        return at==visible_.end()?nullptr:&*at;
    }
private:
    friend class TreeTableElement;
    void refresh() {
        visible_=tree_.visible_rows();
        std::vector<DataTableRow> flat;
        flat.reserve(visible_.size());
        for(const auto& row:visible_) {
            const auto at=std::find_if(rows_.begin(),rows_.end(),[&row](const TreeTableRow& owned) {
                return owned.id==row.id;
            });
            flat.push_back({row.id,at->cells});
        }
        (void)table_->set_rows(std::move(flat));
        (void)table_->select(tree_.selection());
    }
    void table_changed(const DataTableChanged& event) {
        const auto previous=tree_.selection();
        if(event.selected) (void)tree_.select(*event.selected); else tree_.clear_selection();
        auto kind=TreeTableChanged::Kind::selection;
        if(event.kind==DataTableChanged::Kind::scroll) kind=TreeTableChanged::Kind::scroll;
        else if(event.kind==DataTableChanged::Kind::viewport) kind=TreeTableChanged::Kind::viewport;
        emit({kind,previous,tree_.selection(),{}});
    }
    void emit(TreeTableChanged event) {
        if(++revision_==0) ++revision_;
        event_=std::move(event);
        const auto copy=event_; const auto observer=observer_; const auto repaint=repaint_;
        if(observer) observer(copy);
        if(repaint) repaint();
    }
    TreeModel tree_{capacity};
    std::vector<TreeTableRow> rows_;
    std::vector<TreeRow> visible_;
    std::shared_ptr<DataTableState> table_;
    std::uint64_t revision_{1};
    TreeTableChanged event_;
    Observer observer_;
    std::function<void()> repaint_;
};

struct TreeTableStyle {
    DataTableStyle table;
    float indent{16},disclosure_width{20};
};

class TreeTableElement : public Styled<TreeTableElement> {
public:
    using ChangeListener=std::function<void(const TreeTableChanged&,EventContext&)>;
    TreeTableElement(std::string key,std::shared_ptr<TreeTableState> state,TreeTableStyle options={})
        :key_(std::move(key)),state_(std::move(state)),options_(std::move(options)) {
        if(key_.empty() || !state_ || !std::isfinite(options_.indent) || options_.indent<0 ||
           !std::isfinite(options_.disclosure_width) || options_.disclosure_width<=0)
            throw std::invalid_argument("tree table requires a key, owned state and finite dimensions");
        options_.table.sort_columns=false;
        style_.width=percent(100); style_.height=percent(100);
    }
    TreeTableElement& on_changed(ChangeListener listener) { listener_=std::move(listener); return *this; }
    [[nodiscard]] Element render() const {
        const auto state=state_; const auto listener=listener_;
        const auto operate=[state,listener](auto function,EventContext& route) {
            const auto before=state->revision();
            if(!function()) return false;
            if(before!=state->revision() && listener) listener(state->last_change(),route);
            return true;
        };
        auto table=DataTableElement(key_+"/grid",state->table_,options_.table);
        table.on_changed([state,listener](const DataTableChanged& event,EventContext& route) {
            state->table_changed(event);
            if(listener) listener(state->last_change(),route);
        });
        table.cell_content([state,operate,key=key_,options=options_](const DataTableRow& value,std::size_t column)
            ->std::optional<Element> {
            if(column) return {};
            const auto* row=state->visible_row(value.id);
            if(!row) return {};
            const auto id=tree_table_row_id(key,value.id);
            const auto available=std::max(0.0f,state->table().model().columns().front().width-
                                              2*options.table.cell_padding-options.disclosure_width);
            const auto indentation=std::min(available,static_cast<float>(row->depth)*options.indent);
            Insets padding; padding.left=indentation;
            auto cell=div().id(id+"/tree").size_full().flex_row().items_center().padding(padding);
            auto toggle=div().id(tree_table_toggle_id(key,value.id)).w(options.disclosure_width).h_full()
                .shrink(0).flex_row().items_center().justify_center();
            if(row->has_children) {
                toggle.child(text(row->expanded?"\u25be":"\u25b8").id(id+"/toggle-label"))
                    .hover(PaintStyle{}.bg(options.table.hover))
                    .on_click([state,operate,id=value.id](const ClickEvent& click,EventContext& route) {
                        if(click.button==MouseButton::left && operate([&] { return state->toggle(id); },route)) {
                            route.prevent_default(); route.stop_propagation();
                        }
                    });
            }
            cell.child(std::move(toggle)).child(text(value.cells.front()).id(id+"/tree-label"));
            return cell;
        });
        auto root=div().id(key_).style(style_).flex_col().focusable().key_context("TreeTable").child(table.render());
        root.capture_input([state,operate](const InputEvent& event,EventContext& route) {
            const auto* key=std::get_if<KeyEvent>(&event);
            if(!key || !key->pressed || key->modifiers || (key->key!=Key::left && key->key!=Key::right)) return;
            if(operate([&] { return state->navigate(key->key==Key::left?TreeNavigation::left:TreeNavigation::right); },route)) {
                route.prevent_default(); route.stop_propagation();
            }
        });
        root.on_action<TreeTableSelect>([state,operate](const TreeTableSelect& action,EventContext& route) {
            if(!operate([&] { return state->select(action.id); },route)) route.propagate();
        });
        root.on_action<TreeTableSetExpanded>([state,operate](const TreeTableSetExpanded& action,EventContext& route) {
            if(!operate([&] { return state->set_expanded(action.id,action.expanded); },route)) route.propagate();
        });
        return root;
    }
    [[nodiscard]] ElementAccessibilityMetadataLookup accessibility(std::uint64_t base) const {
        const DataTableAccessibilityIds ids(base,state_->table().model().columns().size());
        const auto key=key_;
        const auto max_id=std::numeric_limits<std::uint64_t>::max();
        const auto width=1+2*state_->table().model().columns().size();
        TreeNodeId highest{};
        for(const auto& row:state_->rows()) highest=std::max(highest,row.id);
        const auto last=ids.row(highest);
        if(last>max_id-width || last+width>max_id-1-state_->rows().size()*4)
            throw std::overflow_error("tree table accessibility IDs exhausted");
        const auto extra=last+width+1;
        std::unordered_map<std::string,ElementAccessibilityMetadata> metadata;
        ElementAccessibilityMetadata root;
        root.id=extra; root.role=AccessibilityRole::Group; root.label=options_.table.accessible_label; root.focusable=true;
        metadata.emplace(key,root);
        for(std::size_t index=0;index<state_->rows().size();++index) {
            const auto& owned=state_->rows()[index];
            const auto* row=state_->visible_row(owned.id);
            if(!row) continue;
            const auto row_key=tree_table_row_id(key,owned.id);
            ElementAccessibilityMetadata row_info;
            row_info.id=ids.row(owned.id); row_info.role=AccessibilityRole::Row;
            row_info.label=owned.cells.front()+", level "+std::to_string(row->depth+1)+
                (row->has_children?(row->expanded?", expanded":", collapsed"):"");
            row_info.selected=state_->tree().selection()==owned.id; row_info.focusable=true;
            row_info.expanded=row->has_children && row->expanded;
            metadata.emplace(row_key,std::move(row_info));
            const auto add=[&](std::string id,std::uint64_t number,AccessibilityRole role,std::string label,bool focusable=false) {
                ElementAccessibilityMetadata info;
                info.id=number; info.role=role; info.label=std::move(label); info.focusable=focusable;
                metadata.emplace(std::move(id),std::move(info));
            };
            add(row_key+"/tree",extra+1+index*4,AccessibilityRole::Group,
                "Level "+std::to_string(row->depth+1));
            add(tree_table_toggle_id(key,owned.id),extra+2+index*4,
                row->has_children?AccessibilityRole::Button:AccessibilityRole::Group,
                row->has_children?(row->expanded?"Collapse ":"Expand ")+owned.cells.front():"",row->has_children);
            if(row->has_children)
                add(row_key+"/toggle-label",extra+3+index*4,AccessibilityRole::Label,row->expanded?"Expanded":"Collapsed");
            add(row_key+"/tree-label",extra+4+index*4,AccessibilityRole::Label,owned.cells.front());
        }
        auto fallback=data_table_accessibility(key+"/grid",state_->table(),base,options_.table.accessible_label,false);
        return [metadata=std::move(metadata),fallback=std::move(fallback)](const Element& element)
            ->std::optional<ElementAccessibilityMetadata> {
            const auto at=metadata.find(element.id());
            if(at!=metadata.end()) return at->second;
            return fallback(element);
        };
    }
private:
    std::string key_;
    std::shared_ptr<TreeTableState> state_;
    TreeTableStyle options_;
    ChangeListener listener_;
};

class TreeTableView : public Styled<TreeTableView> {
public:
    TreeTableView(std::string key,std::shared_ptr<TreeTableState> state,TreeTableStyle options={})
        :key_(std::move(key)),state_(std::move(state)),options_(std::move(options)) {
        (void)TreeTableElement(key_,state_,options_);
        style_.width=percent(100); style_.height=percent(100);
    }
    [[nodiscard]] const std::shared_ptr<TreeTableState>& state() const noexcept { return state_; }
    [[nodiscard]] const std::string& key() const noexcept { return key_; }
    [[nodiscard]] Element render(Context<TreeTableView>& cx) {
        auto element=TreeTableElement(key_,state_,options_);
        element.style(style_).on_changed(cx.listener(
            [](TreeTableView& self,const TreeTableChanged& event,Context<TreeTableView>& cx) {
                if(event.kind==TreeTableChanged::Kind::selection || event.kind==TreeTableChanged::Kind::expansion)
                    cx.request_focus(event.selected?tree_table_row_id(self.key_,*event.selected):self.key_+"/grid");
                else if(event.kind==TreeTableChanged::Kind::scroll) cx.request_focus(self.key_+"/grid");
                cx.notify();
            }));
        return element.render();
    }
    [[nodiscard]] ElementAccessibilityMetadataLookup accessibility(std::uint64_t base) const {
        return TreeTableElement(key_,state_,options_).accessibility(base);
    }
private:
    std::string key_;
    std::shared_ptr<TreeTableState> state_;
    TreeTableStyle options_;
};

} // namespace cx::gpui
