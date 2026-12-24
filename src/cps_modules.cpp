// SPDX-License-Identifier: Apache-2.0
#include "cps_modules.hpp"

namespace cx::cps::modules {
namespace {

Error failure(const string& code, const string& message, const Path& source) {
    return Error{code, message, source};
}

bool read_string(const Json& object, const char* key, string& out) {
    if (!object.is_object()) return false;
    auto it = object.find(key);
    if (it == object.end() || !it->is_string()) return false;
    out = it->get<string>();
    return !out.empty();
}

bool same(const Identity& a, const Identity& b) {
    return a.target == b.target && a.compiler == b.compiler &&
           a.toolset == b.toolset && a.crt == b.crt &&
           a.configuration == b.configuration;
}

bool complete(const Identity& i) {
    return !i.target.empty() && !i.compiler.empty() && !i.toolset.empty() &&
           !i.crt.empty() && !i.configuration.empty();
}

} // namespace

Result<std::optional<Request>> request(const Package& package,
                                       const SelectedComponent& component,
                                       const Identity& caller) {
    if (!component.attributes.is_object())
        return std::optional<Request>{};

    const auto attribute = component.attributes.find("cpp_module_metadata");
    if (attribute == component.attributes.end())
        return std::optional<Request>{};

    const Json& metadata = *attribute;
    string spelling;
    if (!metadata.is_object() || !read_string(metadata, "path", spelling))
        return std::unexpected(failure("cpp_module_metadata_invalid",
            "cpp_module_metadata must declare a non-empty path and identity object",
            package.descriptor));

    auto expanded = expand_path(package, spelling);
    if (!expanded)
        return std::unexpected(failure("cpp_module_metadata_path_invalid",
            expanded.error().message, expanded.error().source));
    const Path metadata_path = *expanded;

    Identity declared;
    const auto identity_it = metadata.find("identity");
    if (identity_it == metadata.end() || !identity_it->is_object() ||
        !read_string(*identity_it, "target", declared.target) ||
        !read_string(*identity_it, "compiler", declared.compiler) ||
        !read_string(*identity_it, "toolset", declared.toolset) ||
        !read_string(*identity_it, "crt", declared.crt) ||
        !read_string(*identity_it, "configuration", declared.configuration)) {
        return std::unexpected(failure("cpp_module_identity_missing",
            "cpp_module_metadata lacks a complete declared target/compiler/toolset/CRT/configuration identity",
            metadata_path));
    }

    if (!complete(caller))
        return std::unexpected(failure("cpp_module_caller_identity_missing",
            "caller must provide target, compiler, toolset, CRT, and configuration identity",
            metadata_path));

    if (!same(declared, caller))
        return std::unexpected(failure("cpp_module_identity_mismatch",
            "declared C++ module identity is incompatible with the caller identity",
            metadata_path));

    return std::optional<Request>{Request{metadata_path, caller}};
}

} // namespace cx::cps::modules
