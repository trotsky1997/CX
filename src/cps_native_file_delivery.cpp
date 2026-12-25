// SPDX-License-Identifier: Apache-2.0
#include "cps_native_file_delivery.hpp"

#include <algorithm>
#include <filesystem>
#include <map>
#include <set>
#include <system_error>
#include <utility>

namespace cx::cps {
namespace {
namespace fs = std::filesystem;

bool safe_relative(const Path& path) {
    if (path.empty() || path.has_root_path()) return false;
    for (const auto& part : path) {
        if (part == "..") return false;
        const auto spelling = part.generic_string();
        if (spelling.find(':') != string::npos ||
            spelling.find('\\') != string::npos ||
            spelling.find('\0') != string::npos) return false;
    }
    return true;
}

// Check each existing path component without following a final symlink.
// The source is rechecked by the eventual copier if the filesystem can change.
Result<void> check_source(const Path& source) {
    Path current = source.root_path();
    for (const auto& part : source.relative_path()) {
        current /= part;
        std::error_code ec;
        const auto status = fs::symlink_status(current, ec);
        if (ec) return std::unexpected(Error{"source_status", ec.message(), current});
        if (fs::is_symlink(status))
            return std::unexpected(Error{"source_symlink", "Symlink in source path", current});
    }
    std::error_code ec;
    const auto status = fs::symlink_status(source, ec);
    if (ec) return std::unexpected(Error{"source_status", ec.message(), source});
    if (!fs::is_regular_file(status))
        return std::unexpected(Error{"source_type", "Source is not a regular file", source});
    return {};
}

Path normal_directory(const Path& path) {
    auto root=path.lexically_normal();
    if (!root.has_filename() && root!=root.root_path()) root=root.parent_path();
    return root;
}

bool below(const Path& path, const Path& directory) {
    const auto root=normal_directory(directory);
    auto p = path.begin();
    auto d = root.begin();
    for (; d != root.end(); ++d, ++p)
        if (p == path.end() || *p != *d) return false;
    return p != path.end();
}

bool valid_kind(NativePublicFileKind kind) {
    switch (kind) {
    case NativePublicFileKind::header:
    case NativePublicFileKind::metadata:
    case NativePublicFileKind::generated: return true;
    }
    return false;
}
} // namespace

Result<NativeFileSetPlan> native_file_set_plan(const NativeFileSetInput& input) {
    if (input.package.empty() || !input.source_root.is_absolute() ||
        !input.prefix.is_absolute())
        return std::unexpected(Error{"file_set_input", "Package and absolute roots are required", input.source_root});
    // Reject traversal before normalization so it cannot hide a symlink.
    for (const auto& part : input.source_root)
        if (part == "..") return std::unexpected(Error{"source_root", "Parent traversal in source root", input.source_root});
    for (const auto& part : input.prefix)
        if (part == "..") return std::unexpected(Error{"prefix", "Parent traversal in prefix", input.prefix});

    const Path root = normal_directory(input.source_root);
    NativeFileSetPlan plan;
    plan.package = input.package;
    plan.prefix = normal_directory(input.prefix);
    std::set<Path> destinations;
    std::map<string, std::set<string>> includes;
    for (const auto& file : input.files) {
        if (file.component.empty() || !valid_kind(file.kind) ||
            !safe_relative(file.destination))
            return std::unexpected(Error{"file_set_entry", "Invalid component, kind or destination", file.destination});
        const Path destination = file.destination.lexically_normal();
        if (destination == "." || destination.filename().empty() ||
            !destinations.insert(destination).second)
            return std::unexpected(Error{"file_set_destination", "Empty or duplicate destination", destination});

        if (file.source.empty())
            return std::unexpected(Error{"file_set_source", "Empty source", file.source});
        for (const auto& part : file.source)
            if (part == "..") return std::unexpected(Error{"file_set_source", "Parent traversal in source", file.source});
        const Path source = (file.source.is_absolute() ? file.source : root / file.source).lexically_normal();
        if (!below(source, root))
            return std::unexpected(Error{"source_escape", "Source is outside the declared root", source});
        auto observed = check_source(source);
        if (!observed) {
            auto error = observed.error();
            if (error.code == "source_status") {
                // The requested file is already proven lexically beneath the
                // declared root. Report that relative request, not an absolute
                // failing ancestor, which may reveal unrelated host paths.
                const auto spelling = source.lexically_relative(root).generic_u8string();
                const auto relative = string(spelling.begin(), spelling.end());
                error.message = "Public source " +
                    Json(relative).dump(-1, ' ', false, Json::error_handler_t::replace) +
                    ": " + error.message;
            }
            return std::unexpected(std::move(error));
        }

        if (file.include_directory) {
            const Path& raw = *file.include_directory;
            if (!safe_relative(raw))
                return std::unexpected(Error{"include_directory", "Invalid include directory", raw});
            const Path directory = normal_directory(raw);
            if (directory != "." && !below(destination, directory))
                return std::unexpected(Error{"include_directory", "File is outside its include directory", destination});
            const string spelling = directory == "." ? "@prefix@" : "@prefix@/" + directory.generic_string();
            includes[file.component].insert(spelling);
        }
        plan.copies.push_back({input.package, file.component, file.kind, source, destination});
    }
    std::sort(plan.copies.begin(), plan.copies.end(), [](const auto& a, const auto& b) {
        return a.destination < b.destination;
    });
    for (const auto& [component, paths] : includes) {
        Json values = Json::array();
        for (const auto& path : paths) values.push_back(path);
        plan.component_usage[component] = Json{{"includes", std::move(values)}};
    }
    return plan;
}
} // namespace cx::cps
