// SPDX-License-Identifier: Apache-2.0
#include "cps_header_install_usage.hpp"

#include <algorithm>
#include <map>
#include <utility>

namespace cx::cps {
namespace {

bool safe_relative(const Path& path) {
    if (path.empty() || path.has_root_path()) return false;
    for (const auto& part : path)
        if (part == "..") return false;
    return path.lexically_normal() != ".";
}

bool contained_relative(const Path& path) {
    return safe_relative(path) && path.lexically_normal() != ".";
}

std::unexpected<Error> invalid(const string& message, const Path& source = {}) {
    return std::unexpected(Error{"header-install-usage", message, source});
}

} // namespace

Result<HeaderInstallUsage> export_header_install_usage(
    NativePackageLayout layout, const std::vector<PublicHeaderRoot>& roots) {
    if (layout.package.empty() || !layout.description.is_object())
        return invalid("A named package and CPS description are required");
    auto& description = layout.description;
    if (!description.contains("name") || !description["name"].is_string() ||
        description["name"].get<string>() != layout.package)
        return invalid("CPS description name must match the package name");
    if (!description.contains("components") || !description["components"].is_object())
        return invalid("CPS description must declare components");

    HeaderInstallUsage result;
    result.layout = std::move(layout);
    auto& components = result.layout.description["components"];
    // A destination can be shared by components when it denotes the same file.
    std::map<Path, Path> destinations;
    for (const auto& root : roots) {
        if (root.component.empty() || !components.contains(root.component) ||
            !components[root.component].is_object())
            return invalid("Unknown public header component: " + root.component);
        if (root.source_root.empty() || !safe_relative(root.install_include))
            return invalid("Invalid public include root", root.install_include);
        const Path source_root = root.source_root.lexically_normal();
        const Path install_root = root.install_include.lexically_normal();
        auto& component = components[root.component];
        if (!component.contains("includes")) component["includes"] = Json::array();
        auto* values=&component["includes"];
        if(values->is_object()) {
            if(!values->contains("cpp")) (*values)["cpp"]=Json::array();
            values=&(*values)["cpp"];
        }
        if (!values->is_array()) return invalid("Component includes must be a string array or a cpp language array");
        auto& includes=*values;
        const string spelling = "@prefix@/" + install_root.generic_string();
        const Json include_value = spelling;
        if (std::find(includes.begin(), includes.end(), include_value) == includes.end())
            includes.push_back(include_value);

        for (const auto& header : root.headers) {
            if (header.empty()) return invalid("Empty public header path");
            // Relative declarations are relative to the declared source root.
            const Path source = (header.is_absolute() ? header : source_root / header).lexically_normal();
            const Path relative = source.lexically_relative(source_root);
            if (!contained_relative(relative))
                return invalid("Public header is outside its include root", header);
            const Path destination = (install_root / relative).lexically_normal();
            auto [it, inserted] = destinations.emplace(destination, source);
            if (!inserted && it->second != source)
                return invalid("Conflicting public header destination", destination);
            if (inserted)
                result.files.push_back({result.layout.package, root.component, source, destination});
        }
    }
    return result;
}

} // namespace cx::cps
