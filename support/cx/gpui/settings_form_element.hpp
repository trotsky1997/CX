#pragma once

#include "combo_box_element.hpp"
#include "scroll.hpp"

namespace cx::gpui {

using SettingsValue=std::variant<std::string,bool,std::uint64_t>;
struct SettingsEntry { std::string id; SettingsValue value; };
using SettingsSnapshot=std::vector<SettingsEntry>;
struct SettingsIssue { std::string field,message; };

struct SettingsField {
    enum class Kind { text,boolean,choice };
    std::string id,label,section,description;
    Kind kind{Kind::text};
    SettingsValue initial{std::string{}};
    bool required{},read_only{};
    std::size_t max_bytes{4096};
    std::vector<ComboBoxItem> choices;
    std::function<std::optional<std::string>(const SettingsValue&)> constraint;
    [[nodiscard]] static SettingsField text(std::string id,std::string label,std::string value={}) {
        SettingsField field; field.id=std::move(id); field.label=std::move(label); field.initial=std::move(value); return field;
    }
    [[nodiscard]] static SettingsField boolean(std::string id,std::string label,bool value=false) {
        SettingsField field; field.id=std::move(id); field.label=std::move(label);
        field.kind=Kind::boolean; field.initial=value; return field;
    }
    [[nodiscard]] static SettingsField choice(std::string id,std::string label,std::vector<ComboBoxItem> items,
                                            std::uint64_t value=0) {
        SettingsField field; field.id=std::move(id); field.label=std::move(label);
        field.kind=Kind::choice; field.initial=value; field.choices=std::move(items); return field;
    }
};
struct SettingsFormChanged {
    enum class Kind { draft,applied,reverted,rejected,interaction,scroll,layout };
    Kind kind{};
    std::string field,focus_target;
};
struct SettingsApply { static constexpr std::string_view action_name="gpui.settings.apply"; };
struct SettingsRevert { static constexpr std::string_view action_name="gpui.settings.revert"; };
struct SettingsSet {
    static constexpr std::string_view action_name="gpui.settings.set";
    std::string id;
    SettingsValue value;
};
[[nodiscard]] inline std::string settings_field_id(std::string_view key,std::string_view field) {
    return std::string(key)+"/field/"+std::string(field);
}

class SettingsFormElement;

// UI-owned settings transaction. Apply delegates persistence to the caller;
// failed constraints or persistence leave all committed values unchanged.
class SettingsFormState {
public:
    using ApplyHandler=std::function<std::optional<std::string>(const SettingsSnapshot&)>;
    static constexpr std::size_t capacity=64;
    explicit SettingsFormState(std::vector<SettingsField> fields,ViewId first_widget_id=12000) {
        if(fields.size()>capacity || !first_widget_id ||
           first_widget_id>std::numeric_limits<ViewId>::max()-capacity)
            throw std::invalid_argument("settings form requires a bounded widget ID range");
        std::unordered_set<std::string> ids;
        for(std::size_t index=0;index<fields.size();++index) {
            auto& spec=fields[index];
            if(spec.id.empty() || spec.id.size()>128 || spec.id.find('/')!=std::string::npos ||
               !ids.insert(spec.id).second || !spec.max_bytes || spec.max_bytes>64*1024)
                throw std::invalid_argument("settings fields require unique IDs and bounded text");
            Record record;
            record.spec=std::move(spec); record.applied=record.draft=record.spec.initial;
            const auto id=first_widget_id+index;
            if(record.spec.kind==SettingsField::Kind::text) {
                if(!std::holds_alternative<std::string>(record.draft))
                    throw std::invalid_argument("text setting requires a string");
                record.text=std::make_shared<TextField>(id,combo_box_query_style(),record.spec.max_bytes);
                if(record.text->set_text(std::get<std::string>(record.draft))!=TextField::Result::changed)
                    throw std::invalid_argument("initial text setting is not bounded single-line UTF-8");
            } else if(record.spec.kind==SettingsField::Kind::boolean) {
                if(!std::holds_alternative<bool>(record.draft))
                    throw std::invalid_argument("boolean setting requires a bool");
                record.checkbox=std::make_shared<Checkbox>(record.spec.label,std::get<bool>(record.draft),
                                                           Checkbox::Callback{},combo_box_query_style());
            } else {
                if(!std::holds_alternative<std::uint64_t>(record.draft))
                    throw std::invalid_argument("choice setting requires an item ID");
                for(const auto& option:record.spec.choices)
                    if(option.id>ComboBoxState::capacity)
                        throw std::invalid_argument("settings choice IDs must be in 1..4096");
                record.choice=std::make_shared<ComboBoxState>(id,record.spec.choices,6);
                const auto initial=std::get<std::uint64_t>(record.draft);
                if(initial && !record.choice->select(initial))
                    throw std::invalid_argument("choice setting references a missing or disabled option");
            }
            records_.push_back(std::move(record));
        }
    }
    [[nodiscard]] bool dirty() const noexcept {
        for(const auto& record:records_) if(record.draft!=record.applied) return true;
        return false;
    }
    [[nodiscard]] SettingsSnapshot snapshot(bool draft=true) const {
        SettingsSnapshot result; result.reserve(records_.size());
        for(const auto& record:records_) result.push_back({record.spec.id,draft?record.draft:record.applied});
        return result;
    }
    [[nodiscard]] std::optional<SettingsValue> value(std::string_view id,bool draft=true) const {
        const auto* record=find(id);
        return record?std::optional<SettingsValue>{draft?record->draft:record->applied}:std::nullopt;
    }
    [[nodiscard]] const std::vector<SettingsIssue>& issues() const noexcept { return issues_; }
    [[nodiscard]] const std::string& error() const noexcept { return error_; }
    [[nodiscard]] std::uint64_t revision() const noexcept { return revision_; }
    [[nodiscard]] const SettingsFormChanged& last_change() const noexcept { return event_; }
    [[nodiscard]] float scroll_offset() const noexcept { return scroll_.offset().y; }
    bool set(std::string_view id,SettingsValue value) {
        auto* record=find(id);
        if(!record || record->spec.read_only || value.index()!=record->draft.index()) return false;
        if(record->text) {
            const auto& text=std::get<std::string>(value);
            if(record->text->text()!=text && record->text->set_text(text)!=TextField::Result::changed) return false;
        }
        if(record->choice) {
            const auto choice=std::get<std::uint64_t>(value);
            if(!record->choice->select(choice?std::optional<std::uint64_t>{choice}:std::nullopt)) return false;
        }
        if(record->draft==value) return true;
        record->draft=std::move(value);
        if(record->checkbox) record->checkbox->set_checked(std::get<bool>(record->draft));
        std::erase_if(issues_,[&](const SettingsIssue& issue) { return issue.field==id; });
        error_.clear(); emit({SettingsFormChanged::Kind::draft,record->spec.id,{}});
        return true;
    }
    bool apply() {
        const bool had_problems=!issues_.empty() || !error_.empty();
        issues_.clear(); error_.clear();
        for(const auto& record:records_) {
            if(record.spec.required &&
               ((record.text && std::get<std::string>(record.draft).empty()) ||
                (record.choice && !std::get<std::uint64_t>(record.draft))))
                issues_.push_back({record.spec.id,"A value is required"});
            if(record.spec.constraint) {
                const auto problem=record.spec.constraint(record.draft);
                if(problem) issues_.push_back({record.spec.id,*problem});
            }
        }
        if(!issues_.empty()) { emit({SettingsFormChanged::Kind::rejected,issues_.front().field,{}}); return false; }
        if(!dirty()) {
            if(had_problems) emit({SettingsFormChanged::Kind::applied,{},{}});
            return true;
        }
        const auto values=snapshot();
        if(apply_) {
            const auto problem=apply_(values);
            if(problem) {
                error_=*problem; emit({SettingsFormChanged::Kind::rejected,{},{}}); return false;
            }
        }
        for(auto& record:records_) record.applied=record.draft;
        emit({SettingsFormChanged::Kind::applied,{},{}});
        return true;
    }
    bool revert() {
        bool changed=dirty() || !issues_.empty() || !error_.empty();
        for(auto& record:records_) {
            record.draft=record.applied;
            if(record.text) (void)record.text->set_text(std::get<std::string>(record.draft));
            if(record.checkbox) record.checkbox->set_checked(std::get<bool>(record.draft));
            if(record.choice) {
                changed=changed || record.choice->is_open();
                (void)record.choice->close(false);
                const auto choice=std::get<std::uint64_t>(record.draft);
                (void)record.choice->select(choice?std::optional<std::uint64_t>{choice}:std::nullopt);
            }
        }
        issues_.clear(); error_.clear();
        if(changed) emit({SettingsFormChanged::Kind::reverted,{},{}});
        return true;
    }
    bool scroll_by(float pixels) {
        if(!std::isfinite(pixels)) return false;
        const auto before=scroll_offset();
        scroll_.scroll_by({0,pixels});
        if(before==scroll_offset()) return false;
        emit({SettingsFormChanged::Kind::scroll,{},{}}); return true;
    }
    void on_apply(ApplyHandler handler) { apply_=std::move(handler); }
    void on_changed(std::function<void(const SettingsFormChanged&)> listener) { changed_=std::move(listener); }
    void on_repaint(std::function<void()> repaint) { repaint_=std::move(repaint); }
private:
    friend class SettingsFormElement;
    struct Record {
        SettingsField spec;
        SettingsValue applied,draft;
        std::shared_ptr<TextField> text;
        std::shared_ptr<Checkbox> checkbox;
        std::shared_ptr<ComboBoxState> choice;
        float y{},height{};
    };
    Record* find(std::string_view id) {
        const auto found=std::find_if(records_.begin(),records_.end(),[id](const Record& record) { return record.spec.id==id; });
        return found==records_.end()?nullptr:&*found;
    }
    const Record* find(std::string_view id) const {
        const auto found=std::find_if(records_.begin(),records_.end(),[id](const Record& record) { return record.spec.id==id; });
        return found==records_.end()?nullptr:&*found;
    }
    bool layout(float width,float height,float content) {
        const auto old=scroll_.viewport_size(); const auto offset=scroll_offset();
        const auto extent=scroll_.content_size();
        scroll_.set_viewport_size({width,height}); scroll_.set_content_size({width,content});
        if(old.width==width && old.height==height && extent.height==content && offset==scroll_offset()) return false;
        emit({SettingsFormChanged::Kind::layout,{},{}}); return true;
    }
    void interaction(std::string id,std::string target={}) {
        if(const auto* record=find(id)) scroll_.ensure_visible({0,record->y,1,record->height});
        emit({SettingsFormChanged::Kind::interaction,std::move(id),std::move(target)});
    }
    bool reveal(std::string_view id) {
        const auto* record=find(id);
        if(!record) return false;
        const auto before=scroll_offset();
        scroll_.ensure_visible({0,record->y,1,record->height});
        if(before==scroll_offset()) return false;
        emit({SettingsFormChanged::Kind::scroll,std::string(id),{}});
        return true;
    }
    void emit(SettingsFormChanged event) {
        if(++revision_==0) ++revision_;
        event_=std::move(event);
        const auto value=event_; const auto changed=changed_; const auto repaint=repaint_;
        if(changed) changed(value);
        if(repaint) repaint();
    }
    std::vector<Record> records_;
    std::vector<SettingsIssue> issues_;
    std::string error_;
    ScrollViewport scroll_;
    std::uint64_t revision_{1};
    SettingsFormChanged event_;
    ApplyHandler apply_;
    std::function<void(const SettingsFormChanged&)> changed_;
    std::function<void()> repaint_;
};

class SettingsFormElement : public Styled<SettingsFormElement> {
public:
    using ChangeListener=std::function<void(const SettingsFormChanged&,EventContext&)>;
    SettingsFormElement(std::string key,std::shared_ptr<SettingsFormState> state)
        :key_(std::move(key)),state_(std::move(state)) {
        if(key_.empty() || !state_) throw std::invalid_argument("settings form requires a key and owned state");
        style_.width=percent(100); style_.height=percent(100);
    }
    SettingsFormElement& on_changed(ChangeListener listener) { listener_=std::move(listener); return *this; }
    [[nodiscard]] Element render() const {
        const auto state=state_; const auto listener=listener_;
        const auto report=[state,listener](std::uint64_t before,EventContext& route) {
            if(before!=state->revision() && listener) listener(state->last_change(),route);
        };
        const auto operate=[state,report](auto function,EventContext& route) {
            const auto before=state->revision();
            const auto result=function(); report(before,route); return result;
        };
        auto root=div().id(key_).style(style_).flex_col().key_context("SettingsForm")
            .bg(rgb(0x171c24)).text_color(rgb(0xe9eff8)).text_size(14);
        auto content=div().id(key_+"/content").w_full().shrink(0).flex_col().gap(0).translate(0,-state->scroll_offset());
        float height=0;
        std::string section;
        for(auto& record:state->records_) {
            const auto spec=record.spec;
            const auto key=settings_field_id(key_,spec.id);
            if(!spec.section.empty() && section!=spec.section) {
                section=spec.section;
                content.child(text(section).id(key+"/section").h(30).shrink(0)); height+=30;
            }
            const auto issue=std::find_if(state->issues().begin(),state->issues().end(),[&](const SettingsIssue& issue) {
                return issue.field==spec.id;
            });
            const ComboBoxStyle combo_style;
            float control_height=combo_style.trigger_height;
            if(record.choice && record.choice->is_open())
                control_height+=combo_style.search_height+2*combo_style.padding+
                    static_cast<float>(std::max<std::size_t>(1,record.choice->window_last()-record.choice->window_first()))*
                    combo_style.row_height;
            record.y=height;
            record.height=22+control_height+12+(spec.description.empty()?0:20)+(issue==state->issues().end()?0:22);
            auto field=div().id(key).w_full().h(record.height).shrink(0).flex_col().enabled(!spec.read_only);
            field.child(text(spec.label).id(key+"/label").h(22).shrink(0));
            if(!spec.description.empty())
                field.child(text(spec.description).id(key+"/description").h(20).shrink(0).text_color(rgb(0xa6b5c8)));
            if(record.text) {
                const auto input=record.text;
                input->set_enabled(!spec.read_only);
                auto edit=Element::custom([input](Size size) { return input->measure(size); },
                    [input](Scene& scene,Rect bounds) { input->layout(bounds); return input->paint(scene); });
                edit.id(key+"/input").w_full().h(control_height).shrink(0).focusable();
                edit.on_input([state,input,id=spec.id,operate](const InputEvent& event,EventContext& route) {
                    const auto anchor=input->anchor(),caret=input->caret();
                    const auto result=input->handle(event);
                    if(result==TextField::Result::changed)
                        (void)operate([&] { return state->set(id,input->text()); },route);
                    else if(anchor!=input->anchor() || caret!=input->caret() ||
                            (std::holds_alternative<CompositionEvent>(event) && result==TextField::Result::handled))
                        (void)operate([&] { state->interaction(id); return true; },route);
                    if(result==TextField::Result::handled || result==TextField::Result::changed) {
                        if(!std::holds_alternative<PointerEvent>(event)) route.prevent_default();
                        route.stop_propagation();
                    }
                });
                edit.on_focus([state,input,id=spec.id,operate](const FocusEvent& focus,EventContext& route) {
                    input->set_focused(focus.focused);
                    if(focus.focused) (void)operate([&] { return state->reveal(id); },route);
                });
                field.child(std::move(edit));
            } else if(record.checkbox) {
                const auto checkbox=record.checkbox;
                checkbox->set_enabled(!spec.read_only);
                auto check=Element::custom([](Size size) { return Size{size.width,36}; },
                    [checkbox](Scene& scene,Rect bounds) {
                        checkbox->set_bounds(bounds); checkbox->draw(scene); return scene.complete();
                    });
                check.id(key+"/input").w_full().h(control_height).shrink(0).focusable();
                check.on_click([state,id=spec.id,operate](const ClickEvent& click,EventContext& route) {
                    if(click.button==MouseButton::left &&
                       operate([&] { return state->set(id,!std::get<bool>(*state->value(id))); },route)) {
                        route.prevent_default(); route.stop_propagation();
                    }
                });
                check.on_focus([state,checkbox,id=spec.id,operate](const FocusEvent& focus,EventContext& route) {
                    checkbox->set_focused(focus.focused);
                    if(focus.focused) (void)operate([&] { return state->reveal(id); },route);
                });
                field.child(std::move(check));
            } else {
                ComboBoxStyle options; options.label=spec.label;
                auto choice=ComboBoxElement(key+"/choice",record.choice,options);
                choice.h(control_height);
                choice.on_changed([state,id=spec.id,key,operate](const ComboBoxChanged& event,EventContext& route) {
                    (void)operate([&] {
                        if(event.kind==ComboBoxChanged::Kind::commit || event.kind==ComboBoxChanged::Kind::selection)
                            (void)state->set(id,event.selected.value_or(0));
                        std::string target;
                        if(event.kind==ComboBoxChanged::Kind::open) target=combo_box_query_id(key+"/choice");
                        else if(event.kind==ComboBoxChanged::Kind::commit || event.kind==ComboBoxChanged::Kind::cancel)
                            target=combo_box_trigger_id(key+"/choice");
                        state->interaction(id,std::move(target)); return true;
                    },route);
                });
                field.child(choice.render());
            }
            if(issue!=state->issues().end())
                field.child(text(issue->message).id(key+"/error").h(22).text_color(rgb(0xffb1a6)));
            content.child(std::move(field)); height+=record.height;
        }
        content.h(height);
        auto viewport=Element::custom([](Size) { return Size{}; },
            [state,operate,height](Scene&,Rect bounds) {
                EventContext route; (void)operate([&] { return state->layout(bounds.width,bounds.height,height); },route);
                return true;
            });
        viewport.id(key_+"/viewport").w_full().h(0).grow().shrink(1).flex_col().child(std::move(content));
        viewport.on_input([state,operate](const InputEvent& event,EventContext& route) {
            const auto* pointer=std::get_if<PointerEvent>(&event);
            if(pointer && pointer->kind==PointerEvent::Kind::wheel &&
               operate([&] { return state->scroll_by(pointer->wheel_y); },route)) {
                route.prevent_default(); route.stop_propagation();
            }
        });
        root.child(std::move(viewport));
        if(!state->error().empty()) root.child(text(state->error()).id(key_+"/error").h(24).shrink(0).text_color(rgb(0xffb1a6)));
        auto footer=div().id(key_+"/footer").w_full().h(38).shrink(0).flex_row().gap(8);
        auto apply=div().id(key_+"/apply").h_full().w(100).focusable().enabled(state->dirty())
            .bg(rgb(0x345d8b)).child(text("Apply").id(key_+"/apply-label"));
        apply.on_click([state,operate](const ClickEvent& click,EventContext& route) {
            if(click.button!=MouseButton::left) return;
            (void)operate([&] { return state->apply(); },route); route.prevent_default(); route.stop_propagation();
        });
        auto revert=div().id(key_+"/revert").h_full().w(100).focusable().enabled(state->dirty() || !state->issues().empty() || !state->error().empty())
            .bg(rgb(0x344254)).child(text("Revert").id(key_+"/revert-label"));
        revert.on_click([state,operate](const ClickEvent& click,EventContext& route) {
            if(click.button==MouseButton::left) {
                (void)operate([&] { return state->revert(); },route); route.prevent_default(); route.stop_propagation();
            }
        });
        root.child(footer.child(std::move(apply)).child(std::move(revert)));
        root.on_action<SettingsSet>([state,operate](const SettingsSet& action,EventContext& route) {
            if(!operate([&] { return state->set(action.id,action.value); },route)) route.propagate();
        });
        root.on_action<SettingsApply>([state,operate](const SettingsApply&,EventContext& route) {
            (void)operate([&] { return state->apply(); },route);
        });
        root.on_action<SettingsRevert>([state,operate](const SettingsRevert&,EventContext& route) {
            (void)operate([&] { return state->revert(); },route);
        });
        return root;
    }
    [[nodiscard]] ElementAccessibilityMetadataLookup accessibility(std::uint64_t base) const {
        constexpr std::uint64_t stride=20000;
        if(!base || base>std::numeric_limits<std::uint64_t>::max()-16-capacity_span())
            throw std::invalid_argument("settings accessibility IDs require available space");
        std::unordered_map<std::string,ElementAccessibilityMetadata> metadata;
        const auto add=[&](std::string key,std::uint64_t id,AccessibilityRole role,std::string label,bool focusable=false,
                           std::string value={},bool checked=false) {
            ElementAccessibilityMetadata info;
            info.id=id; info.role=role; info.label=std::move(label); info.focusable=focusable;
            info.value=std::move(value); info.checked=checked;
            metadata.emplace(std::move(key),std::move(info));
        };
        add(key_,base,AccessibilityRole::Group,"Settings");
        add(key_+"/viewport",base+1,AccessibilityRole::Group,"Settings fields");
        add(key_+"/content",base+2,AccessibilityRole::Group,"Settings fields");
        add(key_+"/footer",base+3,AccessibilityRole::Group,"Apply settings");
        add(key_+"/apply",base+4,AccessibilityRole::Button,"Apply settings",true);
        add(key_+"/apply-label",base+5,AccessibilityRole::Label,"Apply");
        add(key_+"/revert",base+6,AccessibilityRole::Button,"Revert settings",true);
        add(key_+"/revert-label",base+7,AccessibilityRole::Label,"Revert");
        add(key_+"/error",base+8,AccessibilityRole::Label,state_->error());
        std::vector<ElementAccessibilityMetadataLookup> choices;
        for(std::size_t index=0;index<state_->records_.size();++index) {
            const auto& record=state_->records_[index];
            const auto key=settings_field_id(key_,record.spec.id);
            const auto start=base+16+index*stride;
            add(key,start,AccessibilityRole::Group,record.spec.label);
            add(key+"/label",start+1,AccessibilityRole::Label,record.spec.label);
            add(key+"/section",start+2,AccessibilityRole::Label,record.spec.section);
            add(key+"/description",start+3,AccessibilityRole::Label,record.spec.description);
            for(const auto& issue:state_->issues()) if(issue.field==record.spec.id)
                add(key+"/error",start+4,AccessibilityRole::Label,issue.message);
            if(record.text) add(key+"/input",start+5,AccessibilityRole::TextInput,record.spec.label,true,
                                std::get<std::string>(record.draft));
            else if(record.checkbox) add(key+"/input",start+5,AccessibilityRole::Checkbox,record.spec.label,true,{},
                                         std::get<bool>(record.draft));
            else {
                ComboBoxStyle options; options.label=record.spec.label;
                choices.push_back(ComboBoxElement(key+"/choice",record.choice,options).accessibility(start+16));
            }
        }
        return [metadata=std::move(metadata),choices=std::move(choices)](const Element& element)
            ->std::optional<ElementAccessibilityMetadata> {
            const auto found=metadata.find(element.id()); if(found!=metadata.end()) return found->second;
            for(const auto& lookup:choices) if(auto info=lookup(element)) return info;
            return {};
        };
    }
private:
    static constexpr std::uint64_t capacity_span() noexcept { return SettingsFormState::capacity*20000ULL; }
    std::string key_;
    std::shared_ptr<SettingsFormState> state_;
    ChangeListener listener_;
};

class SettingsForm : public Styled<SettingsForm> {
public:
    SettingsForm(std::string key,std::shared_ptr<SettingsFormState> state):key_(std::move(key)),state_(std::move(state)) {
        (void)SettingsFormElement(key_,state_);
        style_.width=percent(100); style_.height=percent(100);
    }
    [[nodiscard]] const std::shared_ptr<SettingsFormState>& state() const noexcept { return state_; }
    [[nodiscard]] const std::string& key() const noexcept { return key_; }
    [[nodiscard]] Element render(Context<SettingsForm>& cx) {
        auto form=SettingsFormElement(key_,state_);
        form.style(style_).on_changed(cx.listener(
            [](SettingsForm&,const SettingsFormChanged& event,Context<SettingsForm>& cx) {
                if(!event.focus_target.empty()) cx.request_focus(event.focus_target);
                cx.notify();
            }));
        return form.render();
    }
    [[nodiscard]] ElementAccessibilityMetadataLookup accessibility(std::uint64_t base) const {
        return SettingsFormElement(key_,state_).accessibility(base);
    }
private:
    std::string key_;
    std::shared_ptr<SettingsFormState> state_;
};

} // namespace cx::gpui
