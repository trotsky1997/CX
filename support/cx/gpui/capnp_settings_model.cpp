// SPDX-License-Identifier: Apache-2.0
#include "capnp_settings_model.hpp"
#include <algorithm>
#include <limits>
#include <unordered_set>

namespace cx::gpui {
namespace dynamic=cx::model::capnp::dynamic;
namespace {
using Error=CapnpDataBinding::Error;
using Code=CapnpDataBinding::ErrorCode;
}
CapnpSettingsModel::CapnpSettingsModel(cx::Bytes message,
    cx::model::capnp::schema::LayoutDocument layout,std::string root,std::vector<CapnpSetting> fields)
    :message_(cx::Buffer::copy(message)),layout_(std::move(layout)),root_(std::move(root)),
     fields_(std::move(fields)) {}

std::expected<CapnpSettingsModel::Rows,Error> CapnpSettingsModel::rows(cx::Bytes bytes) const {
    Rows output;
    for(std::size_t index=0;index<fields_.size();++index) {
        const auto& field=fields_[index];
        CapnpDataBinding selected(bytes,layout_,root_,field.path);
        if(selected.initial_error()) return std::unexpected(*selected.initial_error());
        output.push_back({index+1,{field.label,selected.state().get(),selected.path_string()}});
    }
    return output;
}
std::expected<std::shared_ptr<CapnpSettingsModel>,Error> CapnpSettingsModel::create(
    cx::Bytes bytes,cx::model::capnp::schema::LayoutDocument layout,
    std::string root,std::vector<CapnpSetting> fields,ViewId first_widget) {
    const auto fail=[&](std::string message)->std::expected<std::shared_ptr<CapnpSettingsModel>,Error> {
        return std::unexpected(Error{Code::dynamic_model_error,root,std::move(message)});
    };
    if(bytes.size()>message_limit) return fail("Settings message exceeds 8 MiB");
    if(fields.empty() || fields.size()>SettingsFormState::capacity)
        return fail("Select between 1 and 64 scalar fields");
    std::unordered_set<std::string> ids;
    for(std::size_t index=0;index<fields.size();++index) {
        const auto& field=fields[index];
        if(field.id.empty() || field.id.size()>128 || field.id.find('/')!=std::string::npos ||
           !ids.insert(field.id).second || field.path.empty() || field.path.size()>32)
            return fail("Fields require unique bounded IDs and paths of 1 to 32 components");
        for(std::size_t other=0;other<index;++other)
            if(field.path==fields[other].path) return fail("A selected field path is repeated");
    }
    if(!first_widget || first_widget>std::numeric_limits<ViewId>::max()-SettingsFormState::capacity)
        return fail("Settings widget ID range is unavailable");
    auto model=std::shared_ptr<CapnpSettingsModel>(new CapnpSettingsModel(
        bytes,std::move(layout),std::move(root),std::move(fields)));
    auto snapshot=model->rows(model->message());
    if(!snapshot) return std::unexpected(snapshot.error());
    std::vector<SettingsField> form_fields;
    for(const auto& field:model->fields_) {
        auto decoded=dynamic::decode_path(model->message(),model->layout_,model->root_,field.path);
        if(!decoded) return std::unexpected(Error{Code::path_not_found,field.id,decoded.error().message});
        CapnpDataBinding selected(model->message(),model->layout_,model->root_,field.path);
        auto spec=decoded->is<bool>()
            ? SettingsField::boolean(field.id,field.label,decoded->as<bool>())
            : SettingsField::text(field.id,field.label,selected.state().get());
        if(!decoded->is<bool>() &&
           (selected.state().get().size()>64*1024 ||
            !cx::TextView::check(selected.state().get()) ||
            selected.state().get().find_first_of("\r\n")!=std::string::npos))
            return std::unexpected(Error{Code::unsupported_field_type,selected.path_string(),
                "Settings text must be single-line UTF-8 within 64 KiB"});
        spec.max_bytes=64*1024; spec.description=selected.path_string(); spec.section=model->root_;
        form_fields.push_back(std::move(spec));
    }
    model->form_=std::make_shared<SettingsFormState>(std::move(form_fields),first_widget);
    model->committed_.set(std::move(*snapshot));
    model->table_=std::make_unique<ReactiveTableModel<Rows>>(model->committed_,
        std::vector<DataTableColumn>{{"Field",140,80,300},{"Applied value",180,80,600},{"Schema path",240,100,800}},
        [](const Rows& value) { return value; });
    const std::weak_ptr<CapnpSettingsModel> weak=model;
    model->form_->on_apply([weak](const SettingsSnapshot& values)->std::optional<std::string> {
        const auto owner=weak.lock();
        return owner?owner->apply(values):std::optional<std::string>{"Capnp model is disconnected"};
    });
    return model;
}

std::optional<std::string> CapnpSettingsModel::apply(const SettingsSnapshot& values) {
    // Every patch is applied to a private candidate. Late conversion failures
    // leave the message, committed table and SettingsForm applied state intact.
    auto candidate=message_.clone();
    for(const auto& field:fields_) {
        const auto selected=std::find_if(values.begin(),values.end(),
            [&](const auto& entry) { return entry.id==field.id; });
        if(selected==values.end()) return field.id+": Missing setting";
        std::string text;
        if(const auto* value=std::get_if<std::string>(&selected->value)) text=*value;
        else if(const auto* value=std::get_if<bool>(&selected->value)) text=*value?"true":"false";
        else return field.id+": Unsupported setting value";
        CapnpDataBinding binding(candidate.bytes(),layout_,root_,field.path);
        auto result=binding.edit(text);
        if(!result) return result.error().path+": "+result.error().message;
        candidate=cx::Buffer::copy(binding.message());
        if(candidate.size()>message_limit) return field.id+": Patched message exceeds 8 MiB";
    }
    auto updated=rows(candidate.bytes());
    if(!updated) return updated.error().path+": "+updated.error().message;
    message_=std::move(candidate); ++revision_;
    committed_.set(std::move(*updated));
    return {};
}

CapnpSettingsView::CapnpSettingsView(std::string key,std::shared_ptr<CapnpSettingsModel> model,
    std::optional<OwnedImage> preview):key_(std::move(key)),model_(std::move(model)),preview_(std::move(preview)) {
    if(key_.empty() || !model_ || (preview_ && !*preview_))
        throw std::invalid_argument("Capnp settings view requires a key, model and live optional image");
    style_.width=percent(100); style_.height=percent(100);
}
Element CapnpSettingsView::render(Context<CapnpSettingsView>& cx) {
    auto root=div().id(key_).style(style_).flex_col().gap(8).p(10).bg(rgb(0x18202b));
    root.on_action<SettingsSet>(cx.listener(
        [](CapnpSettingsView& self,const SettingsSet& action,Context<CapnpSettingsView>& cx) {
            if(!self.model_->form()->set(action.id,action.value)) { cx.propagate(); return; }
            cx.notify();
        }));
    root.on_action<SettingsApply>(cx.listener(
        [](CapnpSettingsView& self,const SettingsApply&,Context<CapnpSettingsView>& cx) {
            (void)self.model_->form()->apply(); cx.notify();
        }));
    root.on_action<SettingsRevert>(cx.listener(
        [](CapnpSettingsView& self,const SettingsRevert&,Context<CapnpSettingsView>& cx) {
            (void)self.model_->form()->revert(); cx.notify();
        }));
    auto header=div().id(key_+"/heading").w_full().h(60).shrink(0).flex_row().gap(12).items_center();
    if(preview_) header.child(OwnedImageElement(key_+"/preview",*preview_,"Owning asset preview").w(56).h(56).render());
    header.child(text(model_->root_name()+" preferences").id(key_+"/title"));
    root.child(std::move(header));
    auto body=div().id(key_+"/body").w_full().h(0).grow().flex_row().gap(12);
    auto form=SettingsFormElement(key_+"/form",model_->form());
    form.w(0).grow().h_full().on_changed(cx.listener(
        [](CapnpSettingsView&,const SettingsFormChanged& event,Context<CapnpSettingsView>& cx) {
            if(!event.focus_target.empty()) cx.request_focus(event.focus_target);
            cx.notify();
        }));
    auto table=DataTableElement(key_+"/applied",model_->table());
    table.w(0).grow().h_full().on_changed(cx.listener(
        [](CapnpSettingsView&,const DataTableChanged&,Context<CapnpSettingsView>& cx) { cx.notify(); }));
    body.child(form.render()).child(table.render()); root.child(std::move(body));
    auto footer=div().id(key_+"/footer").w_full().h(38).shrink(0).flex_row().gap(10).items_center();
    auto save_button=div().id(key_+"/save").w(150).h_full().focusable().enabled(static_cast<bool>(save_))
        .bg(rgb(0x345d8b)).child(text("Save applied").id(key_+"/save-label"));
    save_button.on_click(cx.listener([](CapnpSettingsView& self,const ClickEvent& event,Context<CapnpSettingsView>& cx) {
        if(event.button!=MouseButton::left) return;
        self.save(); cx.notify(); cx.prevent_default(); cx.stop_propagation();
    }));
    save_button.on_input(cx.listener([](CapnpSettingsView& self,const InputEvent& input,Context<CapnpSettingsView>& cx) {
        const auto* key=std::get_if<KeyEvent>(&input);
        if(!key || !key->pressed || key->repeat || key->modifiers ||
           (key->key!=Key::enter && key->key!=Key::space)) return;
        self.save(); cx.notify(); cx.prevent_default(); cx.stop_propagation();
    }));
    footer.child(std::move(save_button)).child(text(status_).id(key_+"/status"));
    root.child(std::move(footer));
    root.on_action<CapnpSettingsSave>(cx.listener(
        [](CapnpSettingsView& self,const CapnpSettingsSave&,Context<CapnpSettingsView>& cx) {
            if(!self.save_) { cx.propagate(); return; }
            self.save(); cx.notify();
        }));
    return root;
}
void CapnpSettingsView::save() {
    if(!save_) return;
    if(model_->form()->dirty()) { status_="Apply or revert pending changes before saving"; return; }
    if(auto error=save_(model_->message())) status_=std::move(*error);
    else status_="Applied message saved";
}
ElementAccessibilityMetadataLookup CapnpSettingsView::accessibility(std::uint64_t base) const {
    constexpr std::uint64_t table_offset=1400000;
    if(!base || base>std::numeric_limits<std::uint64_t>::max()-table_offset-10000)
        throw std::invalid_argument("Capnp settings accessibility range is unavailable");
    auto form=SettingsFormElement(key_+"/form",model_->form()).accessibility(base+32);
    auto table=DataTableElement(key_+"/applied",model_->table()).accessibility(base+table_offset);
    ElementAccessibilityMetadataLookup image;
    if(preview_) image=OwnedImageElement(key_+"/preview",*preview_,"Owning asset preview").accessibility(base+2);
    return [form=std::move(form),table=std::move(table),image=std::move(image),key=key_,base,status=status_]
        (const Element& element)->std::optional<ElementAccessibilityMetadata> {
        if(element.id()==key || element.id()==key+"/save" || element.id()==key+"/status") {
            ElementAccessibilityMetadata metadata; metadata.id=base;
            metadata.role=AccessibilityRole::Group; metadata.label="Capnp settings";
            if(element.id()==key+"/save") {
                metadata.id=base+3; metadata.role=AccessibilityRole::Button;
                metadata.label="Save applied message"; metadata.focusable=true;
                metadata.activate_action=std::string(CapnpSettingsSave::action_name);
            } else if(element.id()==key+"/status") {
                metadata.id=base+4; metadata.role=AccessibilityRole::Label; metadata.label=status;
            }
            return metadata;
        }
        const std::pair<std::string_view,std::uint64_t> groups[]{
            {"/heading",5},{"/body",7},{"/footer",8}};
        for(const auto& [suffix,offset]:groups) if(element.id()==key+std::string(suffix)) {
            ElementAccessibilityMetadata info; info.id=base+offset;
            info.role=AccessibilityRole::Group; info.label="Preferences";
            return info;
        }
        if(element.id()==key+"/title" || element.id()==key+"/save-label") {
            ElementAccessibilityMetadata info; info.id=base+(element.id()==key+"/title"?6:9);
            info.role=AccessibilityRole::Label; return info;
        }
        if(auto metadata=form(element)) return metadata;
        if(auto metadata=table(element)) return metadata;
        return image?image(element):std::nullopt;
    };
}
} // namespace cx::gpui
