// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "capnp_data_binding.hpp"
#include "reactive_table_model.hpp"
#include "settings_form_element.hpp"
#include "owned_image_element.hpp"

namespace cx::gpui {
struct CapnpSetting {
    std::string id,label;
    std::vector<CapnpDataBinding::PathElement> path;
};
struct CapnpSettingsSave { static constexpr std::string_view action_name="gpui.capnp.save"; };

// A bounded settings transaction over an explicitly supplied ordinary message.
// Only selected non-null scalar fields are editable. No file IO is implicit.
class CapnpSettingsModel : public std::enable_shared_from_this<CapnpSettingsModel> {
public:
    using Error=CapnpDataBinding::Error;
    using Rows=std::vector<DataTableRow>;
    static constexpr std::size_t message_limit=8*1024*1024;
    [[nodiscard]] static std::expected<std::shared_ptr<CapnpSettingsModel>,Error> create(
        cx::Bytes message,cx::model::capnp::schema::LayoutDocument layout,
        std::string root,std::vector<CapnpSetting> fields,ViewId first_widget=42000);
    CapnpSettingsModel(const CapnpSettingsModel&)=delete;
    CapnpSettingsModel& operator=(const CapnpSettingsModel&)=delete;
    [[nodiscard]] const std::shared_ptr<SettingsFormState>& form() const noexcept { return form_; }
    [[nodiscard]] std::shared_ptr<DataTableState> table() const noexcept { return table_->table_state(); }
    [[nodiscard]] cx::Bytes message() const noexcept { return message_.bytes(); }
    [[nodiscard]] cx::Buffer copy_message() const { return message_.clone(); }
    [[nodiscard]] const std::string& root_name() const noexcept { return root_; }
    [[nodiscard]] std::uint64_t revision() const noexcept { return revision_; }
private:
    CapnpSettingsModel(cx::Bytes,cx::model::capnp::schema::LayoutDocument,std::string,
                       std::vector<CapnpSetting>);
    std::optional<std::string> apply(const SettingsSnapshot&);
    std::expected<Rows,Error> rows(cx::Bytes) const;
    cx::Buffer message_;
    cx::model::capnp::schema::LayoutDocument layout_;
    std::string root_;
    std::vector<CapnpSetting> fields_;
    std::shared_ptr<SettingsFormState> form_;
    State<Rows> committed_{Rows{}};
    std::unique_ptr<ReactiveTableModel<Rows>> table_;
    std::uint64_t revision_{};
};

// Normal Element/View consumer. SettingsForm owns all editors; DataTable shows
// the last complete committed wire-message snapshot, with stable field IDs.
class CapnpSettingsView : public Styled<CapnpSettingsView> {
public:
    CapnpSettingsView(std::string key,std::shared_ptr<CapnpSettingsModel> model,
                      std::optional<OwnedImage> preview={});
    [[nodiscard]] const std::shared_ptr<CapnpSettingsModel>& model() const noexcept { return model_; }
    using Save=std::function<std::optional<std::string>(cx::Bytes)>;
    CapnpSettingsView& on_save(Save save) { save_=std::move(save); return *this; }
    [[nodiscard]] const std::string& status() const noexcept { return status_; }
    [[nodiscard]] Element render(Context<CapnpSettingsView>&);
    [[nodiscard]] ElementAccessibilityMetadataLookup accessibility(std::uint64_t base) const;
private:
    std::string key_;
    std::shared_ptr<CapnpSettingsModel> model_;
    std::optional<OwnedImage> preview_;
    void save();
    Save save_;
    std::string status_{"Apply edits to update the owned message"};
};
} // namespace cx::gpui
