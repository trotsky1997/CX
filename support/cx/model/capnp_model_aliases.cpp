// SPDX-License-Identifier: Apache-2.0
#include "capnp_model_aliases.hpp"
namespace cx::model::capnp::schema {
namespace {
dynamic::Result<::cx::json::value> apply_alias_map(
    const ::cx::json::value& input, const std::map<std::string,std::string>& aliases) {
    using namespace dynamic;
    if (!input.is<cx::json::object>())
        return std::unexpected(dynamic::Error{dynamic::ErrorCode::type_mismatch, "$", "Model input must be an object"});
    cx::json::object output;
    for (const auto& [name, value] : input.as<cx::json::object>()) {
        const auto alias = aliases.find(name);
        const auto& canonical = alias == aliases.end() ? name : alias->second;
        if (!output.emplace(canonical, value).second)
            return std::unexpected(dynamic::Error{dynamic::ErrorCode::duplicate_field,
                dynamic::detail::member_path("$", canonical), "Multiple values for the same model field"});
    }
    return cx::json::value(std::move(output));
}
} // namespace

dynamic::Result<::cx::json::value> apply_model_aliases(
    const ::cx::json::value& input, const ModelDescription& description) {
    if (!description.document || !description.errors.empty())
        return std::unexpected(dynamic::Error{dynamic::ErrorCode::invalid_layout, "$", "Model description is incomplete"});
    return apply_alias_map(input,description.alias_to_field);
}

dynamic::Result<::cx::json::value> apply_model_aliases(
    const ::cx::json::value& input, const TypedModelBinding& binding) {
    return apply_alias_map(input,binding.alias_to_field);
}

dynamic::Result<::cx::Buffer> encode_model_with_aliases(
    const ::cx::json::value& input, const TypedModelBinding& binding, dynamic::Options options) {
    auto canonical=apply_model_aliases(input,binding);
    if(!canonical)return std::unexpected(canonical.error());
    return dynamic::encode(*canonical,binding.layout,binding.root,options);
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
