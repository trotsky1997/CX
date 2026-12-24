// SPDX-License-Identifier: Apache-2.0
#include "cps_native_module_requirements.hpp"

#include <algorithm>
#include <utility>

namespace cx::cps::native_modules {
namespace {

bool same_identity(const modules::Identity& a, const modules::Identity& b) {
    return a.target == b.target && a.compiler == b.compiler &&
           a.toolset == b.toolset && a.crt == b.crt &&
           a.configuration == b.configuration;
}

bool is_file_set_path(const Path& path, const std::vector<FileSetEntry>& entries) {
    return std::any_of(entries.begin(), entries.end(), [&](const FileSetEntry& entry) {
        return entry.resolved == path;
    });
}

Error failure(string code, string message, Path source = {}) {
    return Error{std::move(code), std::move(message), std::move(source)};
}

} // namespace

Result<std::optional<Requirements>> select(
    const Package& package, const SelectedComponent& component,
    const modules::Identity& caller, const std::vector<FileSetEntry>& file_sets,
    const std::vector<DeclaredFile>& files,
    const std::optional<string>& module_abi) {
    auto requested = modules::request(package, component, caller);
    if (!requested) return std::unexpected(requested.error());
    if (!requested->has_value()) return std::optional<Requirements>{};

    const auto& request = requested->value();
    if (!same_identity(request.identity, caller)) {
        return std::unexpected(failure(
            "module_identity_mismatch",
            "CPS module metadata does not match the caller target, toolchain, ABI, and configuration.",
            request.metadata_path));
    }

    Requirements result;
    result.identity = request.identity;
    if (!module_abi || module_abi->empty()) {
        result.status = Status::unsupported_abi;
        return std::optional<Requirements>{std::move(result)};
    }

    for (const auto& file : files) {
        if (!is_file_set_path(file.path, file_sets)) {
            return std::unexpected(failure(
                "module_file_not_declared",
                "A CPS module input is not present in the selected component's expanded file sets.",
                file.path));
        }
        result.compiler_inputs.push_back(CompilerInput{file.kind, file.path});
    }
    return std::optional<Requirements>{std::move(result)};
}

} // namespace cx::cps::native_modules
