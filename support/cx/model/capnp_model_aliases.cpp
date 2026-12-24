// SPDX-License-Identifier: Apache-2.0
#include "capnp_model_aliases.hpp"
namespace cx::model::capnp::schema {
dynamic::Result<::cx::json::value> apply_model_aliases(
    const ::cx::json::value& input, const ModelDescription& description) {
    using namespace dynamic;
    if (!description.document || !description.errors.empty())
        return std::unexpected(dynamic::Error{dynamic::ErrorCode::invalid_layout, "$", "Model description is incomplete"});
    if (!input.is<cx::json::object>())
        return std::unexpected(dynamic::Error{dynamic::ErrorCode::type_mismatch, "$", "Model input must be an object"});
    cx::json::object output;
    for (const auto& [name, value] : input.as<cx::json::object>()) {
        const auto alias = description.alias_to_field.find(name);
        const auto& canonical = alias == description.alias_to_field.end() ? name : alias->second;
        if (!output.emplace(canonical, value).second)
            return std::unexpected(dynamic::Error{dynamic::ErrorCode::duplicate_field,
                dynamic::detail::member_path("$", canonical), "Multiple values for the same model field"});
    }
    return cx::json::value(std::move(output));
}
dynamic::Result<::cx::Buffer> encode_model_with_aliases(
    const ::cx::json::value& input, const ModelDescription& description,
    std::string_view root, dynamic::Options options) {
    auto canonical = apply_model_aliases(input, description);
    if (!canonical) return std::unexpected(canonical.error());
    auto layout = layout_document(*description.document);
    if (!layout)
        return std::unexpected(dynamic::Error{dynamic::ErrorCode::invalid_layout, "$", layout.error().message});
    return dynamic::encode(*canonical, *layout, root, options);
}
}
