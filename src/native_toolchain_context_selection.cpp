// SPDX-License-Identifier: Apache-2.0
#include "native_toolchain_context_selection.hpp"

namespace cx {
namespace {
bool nonempty_string(const Json& object, const char* field) {
    return object.is_object() && object.contains(field) &&
           object.at(field).is_string() && !object.at(field).get<string>().empty();
}

bool matches(const Json& row, const char* field, const string& value) {
    return nonempty_string(row, field) && row.at(field).get<string>() == value;
}

bool valid_key(const NativeToolchainContextKey& key) {
    return !key.project.empty() && !key.target.empty() &&
           !key.profile.empty() && !key.source.empty();
}
} // namespace

NativeToolchainSelection select_native_toolchain_context(
    const Json& rows, const NativeToolchainContextKey& key) {
    using Status = NativeToolchainSelectionStatus;
    if (!valid_key(key) || !rows.is_array()) return {Status::invalid_request, std::nullopt};

    const Json* candidate = nullptr;
    for (const auto& row : rows) {
        if (!matches(row, "kind", "native") || !matches(row, "project", key.project) ||
            !matches(row, "target", key.target) || !matches(row, "profile", key.profile) ||
            !matches(row, "source", key.source)) continue;
        if (candidate) return {Status::ambiguous, std::nullopt};
        candidate = &row;
    }
    if (!candidate) return {Status::not_found, std::nullopt};
    if (!candidate->contains("compiler")) return {Status::invalid_row, std::nullopt};
    const auto& compiler = candidate->at("compiler");
    if (!nonempty_string(compiler, "family") || !nonempty_string(compiler, "executable") ||
        !nonempty_string(compiler, "directory") || !compiler.contains("arguments") ||
        !compiler.at("arguments").is_array()) return {Status::invalid_row, std::nullopt};

    Strings arguments;
    for (const auto& argument : compiler.at("arguments")) {
        if (!argument.is_string()) return {Status::invalid_row, std::nullopt};
        arguments.push_back(argument.get<string>());
    }

    NativeToolchainContext context;
    context.key = key;
    context.compiler_family = compiler.at("family").get<string>();
    context.executable = fs::u8path(compiler.at("executable").get<string>());
    context.directory = fs::u8path(compiler.at("directory").get<string>());
    context.arguments = std::move(arguments);
    if (candidate->contains("cpp2Origin") && !candidate->at("cpp2Origin").is_null())
        context.cpp2_origin = candidate->at("cpp2Origin");
    return {Status::selected, std::move(context)};
}

} // namespace cx
