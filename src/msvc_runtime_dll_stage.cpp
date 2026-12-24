// SPDX-License-Identifier: Apache-2.0
#include "msvc_runtime_dll_stage.hpp"

#include <algorithm>
#include <filesystem>
#include <map>
#include <system_error>
#include <utility>

namespace cx::msvc {
namespace {
namespace disk = std::filesystem;

std::string name_key(std::string name) {
    for (char& c : name)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return name;
}

void diagnostic(Json& diagnostics, const char* code, const std::string& message,
                const Path& source, const Path& destination) {
    diagnostics.push_back({{"code", code}, {"message", message},
                           {"source", cx::u8(source)},
                           {"destination", cx::u8(destination)}});
}

Json entry_json(const RuntimeDllStageEntry& entry) {
    return {{"source", cx::u8(entry.source)},
            {"destination", cx::u8(entry.destination)},
            {"dependencies", entry.dependencies}};
}

bool same_file(const Path& a, const Path& b) {
    if (a == b) return true;
    std::error_code ec;
    return disk::equivalent(a, b, ec) && !ec;
}
} // namespace

RuntimeDllStagePlan plan_runtime_dlls(const std::vector<RuntimeDllDeclaration>& declarations,
                                     const RuntimeDllStageOptions& options) {
    RuntimeDllStagePlan plan;
    plan.options = options;
    plan.declarations = declarations;
    std::error_code ec;
    if (options.destination_directory.empty()) {
        diagnostic(plan.diagnostics, "invalid-destination", "Destination directory is empty", {}, {});
        return plan;
    }
    const Path directory = disk::absolute(options.destination_directory, ec).lexically_normal();
    if (ec) {
        diagnostic(plan.diagnostics, "invalid-destination", ec.message(), {}, options.destination_directory);
        return plan;
    }
    plan.options.destination_directory = directory;
    std::map<std::string, std::size_t> destinations;
    for (const auto& declaration : declarations) {
        const Path basename = declaration.source.filename();
        const auto name = cx::u8(basename);
        const Path destination = directory / basename;
        if (declaration.dependency.empty() || declaration.source.empty() || name.empty() ||
            name == "." || name == ".." || name.find_first_of("/\\:") != std::string::npos ||
            name.find('\0') != std::string::npos || name.back() == '.' || name.back() == ' ') {
            diagnostic(plan.diagnostics, "invalid-declaration", "A dependency identity and valid source filename are required",
                       declaration.source, destination);
            continue;
        }
        Path source = disk::canonical(declaration.source, ec);
        if (ec) {
            diagnostic(plan.diagnostics, "invalid-source", ec.message(), declaration.source, destination);
            ec.clear();
            continue;
        }
        const bool regular = disk::is_regular_file(source, ec);
        if (ec || !regular) {
            diagnostic(plan.diagnostics, "invalid-source", ec ? ec.message() : "Source is not a regular file",
                       source, destination);
            ec.clear();
            continue;
        }
        const auto key = name_key(name);
        const auto found = destinations.find(key);
        if (found != destinations.end()) {
            auto& previous = plan.entries[found->second];
            if (same_file(previous.source, source)) {
                if (std::find(previous.dependencies.begin(), previous.dependencies.end(), declaration.dependency) == previous.dependencies.end())
                    previous.dependencies.push_back(declaration.dependency);
            } else {
                Json collision = {{"code", "destination-collision"},
                                  {"message", "Different sources declare the same destination filename"},
                                  {"destination", cx::u8(destination)},
                                  {"source", cx::u8(source)}, {"dependency", declaration.dependency},
                                  {"existingSource", cx::u8(previous.source)},
                                  {"existingDependencies", previous.dependencies}};
                plan.diagnostics.push_back(std::move(collision));
            }
            continue;
        }
        destinations.emplace(key, plan.entries.size());
        plan.entries.push_back({source, destination, {declaration.dependency}});
    }
    // Check all sources, including sources belonging to other entries, before
    // allowing any destination to be replaced.
    for (const auto& entry : plan.entries) {
        ec.clear();
        const auto status = disk::symlink_status(entry.destination, ec);
        if (ec == std::errc::no_such_file_or_directory) ec.clear();
        if (ec) {
            diagnostic(plan.diagnostics, "destination-error", ec.message(), entry.source, entry.destination);
            continue;
        }
        if (!disk::exists(status)) continue;
        if (disk::is_symlink(status) || !disk::is_regular_file(status)) {
            diagnostic(plan.diagnostics, "unsafe-destination", "Destination must be an ordinary file", entry.source, entry.destination);
            continue;
        }
        bool aliases_source = false;
        for (const auto& declaration : declarations) {
            if (same_file(declaration.source, entry.destination)) {
                aliases_source = true;
                break;
            }
        }
        if (aliases_source) {
            diagnostic(plan.diagnostics, "source-destination-alias", "Destination aliases a declared source", entry.source, entry.destination);
        } else if (!options.replace) {
            diagnostic(plan.diagnostics, "destination-exists", "Replacement was not requested", entry.source, entry.destination);
        }
    }
    plan.ok = plan.diagnostics.empty();
    return plan;
}

Json stage_runtime_dlls(const RuntimeDllStagePlan& requested) {
    const auto plan = plan_runtime_dlls(requested.declarations, requested.options);
    Json report = {{"ok", false}, {"entries", Json::array()}, {"copied", Json::array()},
                   {"diagnostics", plan.diagnostics}};
    for (const auto& entry : plan.entries) report["entries"].push_back(entry_json(entry));
    if (!plan.ok) return report;
    if (plan.entries.empty()) {
        report["ok"] = true;
        return report;
    }
    std::error_code ec;
    disk::create_directories(plan.options.destination_directory, ec);
    if (ec) {
        diagnostic(report["diagnostics"], "directory-create-failed", ec.message(), {}, plan.options.destination_directory);
        return report;
    }
    for (const auto& entry : plan.entries) {
        const auto mode = plan.options.replace ? disk::copy_options::overwrite_existing : disk::copy_options::none;
        ec.clear();
        const bool copied = disk::copy_file(entry.source, entry.destination, mode, ec);
        if (ec || !copied) {
            diagnostic(report["diagnostics"], "copy-failed", ec ? ec.message() : "File was not copied",
                       entry.source, entry.destination);
            return report;
        }
        report["copied"].push_back(entry_json(entry));
    }
    report["ok"] = true;
    return report;
}

} // namespace cx::msvc
