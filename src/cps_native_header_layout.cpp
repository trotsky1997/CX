// SPDX-License-Identifier: Apache-2.0
#include "cps_native_header_layout.hpp"

#include <algorithm>
#include <map>
#include <utility>

namespace cx::cps {
namespace {

bool safe_destination(const Path& path) {
    if (path.empty() || path.has_root_path()) return false;
    for (const auto& part : path) {
        const auto spelling = part.generic_string();
        if (part == ".." || spelling.find(':') != string::npos ||
            spelling.find('\\') != string::npos ||
            spelling.find('\0') != string::npos) return false;
    }
    const Path normalized = path.lexically_normal();
    return normalized != "." && !normalized.filename().empty();
}

bool has_parent_traversal(const Path& path) {
    for (const auto& part : path)
        if (part == "..") return true;
    return false;
}

} // namespace

Result<NativeHeaderLayout> native_header_layout(const NativeFileSetPlan& plan) {
    if (plan.package.empty() || !plan.prefix.is_absolute() ||
        has_parent_traversal(plan.prefix))
        return std::unexpected(Error{"header_layout_input", "Package and absolute prefix are required", plan.prefix});

    NativeHeaderLayout layout;
    layout.package = plan.package;
    const Path prefix = plan.prefix.lexically_normal();
    std::map<Path, const NativeFileCopy*> destinations;
    for (const auto& copy : plan.copies) {
        if (copy.kind != NativePublicFileKind::header) continue;
        if (copy.package != plan.package || copy.component.empty() ||
            !copy.source.is_absolute() || has_parent_traversal(copy.source) ||
            !safe_destination(copy.destination))
            return std::unexpected(Error{"header_layout_entry", "Invalid header copy", copy.destination});

        const Path destination = copy.destination.lexically_normal();
        const auto [it, inserted] = destinations.emplace(destination, &copy);
        if (!inserted) {
            const auto& previous = *it->second;
            if (previous.component == copy.component &&
                previous.source.lexically_normal() == copy.source.lexically_normal())
                continue;
            return std::unexpected(Error{"header_layout_conflict", "Headers claim the same install destination", destination});
        }
        layout.components[copy.component].push_back({
            "includes", "@prefix@/" + destination.generic_string(), prefix / destination});
    }
    for (auto& [component, entries] : layout.components) {
        std::sort(entries.begin(), entries.end(), [](const auto& a, const auto& b) {
            return a.logical < b.logical;
        });
    }
    return layout;
}

} // namespace cx::cps
