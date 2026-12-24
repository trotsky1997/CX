// SPDX-License-Identifier: Apache-2.0
#include "../examples/gpui-model-settings/application.hpp"
#include <cassert>
#include <ranges>

using namespace cx::gpui;
void draw(View<CapnpSettingsView>& view,Scene& scene) {
    for(unsigned count=0;count<16;++count) {
        scene.clear(); std::string error;
        assert(view.draw(scene,{0,0,1000,620},error));
        if(!view.needs_frame()) return;
    }
    assert(false && "Layout failed to settle");
}
int main() {
    namespace cap=cx::model::capnp;
    auto application=preferences_example::open(); assert(application);
    auto model=application->model;
    const auto original=model->copy_message();
    assert(application->rgba_preview.width==56 && application->rgba_preview.rgba.size()==56*56*4);
    unsigned saved=0;
    cx::Buffer saved_message;
    CapnpSettingsView preferences("settings",model,application->preview);
    preferences.on_save([&](cx::Bytes bytes)->std::optional<std::string> {
        ++saved; saved_message=cx::Buffer::copy(bytes); return {};
    });
    View<CapnpSettingsView> view(std::move(preferences));
    Scene scene; draw(view,scene);
    const auto set=[&](std::string id,SettingsValue value) {
        assert(view.dispatch_action(Action::of(SettingsSet{std::move(id),std::move(value)})).handled);
        draw(view,scene);
    };
    auto table=model->table();
    assert(table->select(2) && table->sort(0,false));
    set("compiler",std::string("cxc-new"));
    set("jobs",std::string("70000")); // Fails after a valid first patch.
    assert(model->form()->dirty() && model->revision()==0);
    assert(view.dispatch_action(Action::of(CapnpSettingsSave{})).handled); draw(view,scene);
    assert(saved==0 && view.model().status().find("pending")!=std::string::npos);
    assert(view.dispatch_action(Action::of(SettingsApply{})).handled); draw(view,scene);
    assert(model->form()->dirty() && model->revision()==0);
    assert(model->form()->error().find("Preferences.jobs")!=std::string::npos);
    assert(std::ranges::equal(original.bytes(),model->message()));
    const auto compiler_row=[&]()->std::string {
        for(const auto& row:table->model().rows()) if(row.id==1) return row.cells[1];
        return {};
    };
    assert(compiler_row()=="cxc");
    set("jobs",std::string("12"));
    set("format",false);
    assert(view.dispatch_action(Action::of(SettingsApply{})).handled); draw(view,scene);
    assert(!model->form()->dirty() && model->revision()==1 && compiler_row()=="cxc-new");
    assert(table->model().selected_id()==2 && table->sort_order() && !table->sort_order()->ascending);
    assert(view.dispatch_action(Action::of(CapnpSettingsSave{})).handled); draw(view,scene);
    assert(saved==1 && std::ranges::equal(saved_message.bytes(),model->message()));
    auto schema=cap::schema::parse(preferences_example::schema_source); assert(schema);
    auto layout=cap::schema::layout_document(*schema); assert(layout);
    auto decoded=cap::dynamic::decode(model->message(),*layout,"Preferences"); assert(decoded);
    assert(decoded->at("compiler").string()=="cxc-new" && decoded->at("jobs").integer()==12);
    assert(!decoded->at("formatOnSave").as<bool>());
    assert(decoded->at("workspace").string()=="kept outside the editable field selection");
    set("compiler",std::string("unapplied"));
    assert(view.dispatch_action(Action::of(SettingsRevert{})).handled); draw(view,scene);
    assert(!model->form()->dirty() && model->revision()==1);
    assert(std::get<std::string>(*model->form()->value("compiler"))=="cxc-new");
    const auto snapshot=view.accessibility_snapshot(view.model().accessibility(1));
    bool input=false,save=false;
    for(const auto* node:snapshot.tree().ordered()) {
        input|=node->role==AccessibilityRole::TextInput && node->label=="Compiler" && node->value=="cxc-new";
        save|=node->role==AccessibilityRole::Button && node->label=="Save applied message";
    }
    assert(input && save);
    bool image=false;
    for(const auto& command:scene.commands()) image|=std::holds_alternative<DrawImage>(command);
    assert(image && scene.owned_image_store()==application->resources->image_store().get());
    application->resources.reset();
    application->preview=OwnedImage{};
    assert(scene.owned_image_store() && scene.complete());
    auto invalid=CapnpSettingsModel::create(model->message(),*layout,"Preferences",
        {{"bad","Missing",{std::string("absent")}}});
    assert(!invalid && invalid.error().path=="Preferences.absent");
    auto repeated=CapnpSettingsModel::create(model->message(),*layout,"Preferences",
        {{"a","A",{std::string("compiler")}},{"b","B",{std::string("compiler")}}});
    assert(!repeated);
}
