// SPDX-License-Identifier: Apache-2.0
#include "native_resource_stage.hpp"

#include <filesystem>
#include <algorithm>
#include <cctype>
#include <functional>
#include <system_error>
#include <utility>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace cx {
namespace {
namespace fs = std::filesystem;

[[noreturn]] void stage_error(const string &message) {
    fail("native-resource-stage", message);
}

bool safe_resource(const string &name) {
    if (name.empty() || name.front() == '/' || name.find('\\') != string::npos ||
        name.find(':') != string::npos || name.find('\0') != string::npos)
        return false;
    size_t start = 0;
    while (start <= name.size()) {
        const auto end = name.find('/', start);
        const auto part = name.substr(start, end == string::npos ? end : end - start);
        if (part.empty() || part == "." || part == "..") return false;
        if (end == string::npos) break;
        start = end + 1;
    }
    return true;
}

void ordinary_path(const Path &absolute, bool directory, bool create) {
    Path current = absolute.root_path();
    std::error_code ec;
    for (const auto &part : absolute.relative_path()) {
        current /= part;
        auto status = fs::symlink_status(current, ec);
        if (ec == std::errc::no_such_file_or_directory) ec.clear();
        if (ec) stage_error("cannot inspect resource path " + u8(current) + ": " + ec.message());
        if (!fs::exists(status)) {
            if (!create || (!directory && current == absolute))
                stage_error("resource path does not exist: " + u8(current));
            fs::create_directory(current, ec);
            if (ec) stage_error("cannot create resource directory " + u8(current) + ": " + ec.message());
            status = fs::symlink_status(current, ec);
            if (ec) stage_error("cannot inspect created resource directory: " + u8(current));
        }
        if (fs::is_symlink(status)) stage_error("resource path contains a symlink: " + u8(current));
#ifdef _WIN32
        const auto attributes = GetFileAttributesW(current.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_REPARSE_POINT))
            stage_error("resource path is unavailable or contains a reparse point: " + u8(current));
#endif
        if (current == absolute && !directory) {
            if (!fs::is_regular_file(status)) stage_error("resource source is not an ordinary file: " + u8(current));
        } else if (!fs::is_directory(status))
            stage_error("resource ancestor is not an ordinary directory: " + u8(current));
    }
}
string folded(string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return value;
}
Json stage_declared_resources(const Plan &plan, const Json &declared, const Path &app_resource_directory) {
    if (app_resource_directory.empty()) stage_error("app resource directory is empty");
    const Path destination = fs::absolute(app_resource_directory).lexically_normal();
    const auto workspace = fs::absolute(plan.root).lexically_normal();
    if (destination.filename().empty() || destination == workspace || inside(destination, workspace))
        stage_error("app resource directory must be a dedicated directory, not a workspace ancestor");
    struct Copy { Path source; Path relative; Json declaration; };
    std::vector<Copy> copies;
    copies.reserve(declared.at("outputs").size());
    std::set<string> names;
    for (const auto &entry : declared.at("outputs")) {
        const auto name = entry.at("resource").get<string>();
        if (!safe_resource(name)) stage_error("invalid declared resource name: " + name);
        const auto portable = folded(name);
        for (const auto &other : names)
            if (other == portable || other.starts_with(portable + "/") || portable.starts_with(other + "/"))
                stage_error("resource destination collision between " + other + " and " + name);
        names.insert(portable);
        const Path source = fs::absolute(path(entry.at("path").get<string>())).lexically_normal();
        if (!inside(workspace, source)) stage_error("resource source is outside the workspace: " + u8(source));
        if (inside(destination, source)) stage_error("managed resource directory contains a source: " + u8(source));
        ordinary_path(source, false, false);
        copies.push_back({source, path(name), entry});
    }

    // Prepare all bytes in a sibling directory first. The caller's destination
    // is not touched until every declared source has been copied.
    const Path parent = destination.parent_path();
    if (parent.empty()) stage_error("app resource directory has no parent");
    ordinary_path(parent, true, true);
    std::error_code ec;
    const auto prior = fs::symlink_status(destination, ec);
    if (ec == std::errc::no_such_file_or_directory) ec.clear();
    if (ec) stage_error("cannot inspect app resource destination: " + ec.message());
    if (fs::exists(prior)) ordinary_path(destination, true, false);
    const Path staged = parent / (destination.filename().string() + ".cx-stage-" + nonce());
    if (!fs::create_directory(staged, ec) || ec) stage_error("cannot create an exclusive resource staging directory: " + ec.message());
    const Path backup = parent / (destination.filename().string() + ".cx-backup-" + nonce());
    bool destination_moved = false;
    Json cleanup = nullptr;
    try {
        for (const auto &copy : copies) {
            const Path target = staged / copy.relative;
            fs::create_directories(target.parent_path());
            fs::copy_file(copy.source, target, fs::copy_options::none);
        }
        if (fs::exists(destination)) {
            if (!fs::is_directory(destination) || fs::is_symlink(fs::symlink_status(destination)))
                stage_error("app resource destination is not an ordinary directory");
            fs::rename(destination, backup);
            destination_moved = true;
        }
        fs::rename(staged, destination);
        if (destination_moved) {
            std::error_code cleanup_error;
            fs::remove_all(backup, cleanup_error);
            if (cleanup_error) cleanup = {{"path", u8(backup)}, {"message", cleanup_error.message()}};
        }
    } catch (const std::exception &error) {
        std::error_code ignored;
        if (destination_moved && !fs::exists(destination)) fs::rename(backup, destination, ignored);
        fs::remove_all(staged, ignored);
        stage_error(string("resource staging failed: ") + error.what());
    }

    Json mapping = Json::array();
    for (const auto &copy : copies) {
        auto item = copy.declaration;
        item["source"] = u8(copy.source);
        item["destination"] = u8((destination / copy.relative).lexically_normal());
        item["state"] = "copied";
        mapping.push_back(std::move(item));
    }
    Json result{{"format", "cx-native-resource-stage/1"}, {"ok", true}, {"state", "committed"},
        {"directory", u8(destination)}, {"copies", std::move(mapping)}};
    if (!cleanup.is_null()) result["cleanupPending"] = std::move(cleanup);
    return result;
}
} // namespace

Json stage_native_resources(const Plan &plan, const Path &app_resource_directory) {
    return stage_declared_resources(plan, native_resource_outputs(plan), app_resource_directory);
}

Json native_resource_stage_requests(const Plan &plan, const std::map<string, Path> &products) {
    const auto declared = native_resource_outputs(plan);
    Json applications = Json::array();
    std::vector<Path> destinations;
    for (const auto &[id, node] : plan.nodes) {
        const auto native = node.cfg.value("native", Json::object());
        if (!native.contains("resourceStage") || node.is_host) continue;
        const auto where = u8(node.dir/"cx.toml") + ": native.resource-stage";
        if (native.value("kind", string{}) != "app") stage_error(where + " requires a target application");
        const auto settings = native.at("resourceStage");
        if (!settings.is_object()) stage_error(where + " must be an object");
        for (const auto &[field, _] : settings.items())
            if (field != "directory") stage_error(where + " has an unsupported field: " + field);
        if (settings.contains("directory") && !settings.at("directory").is_string())
            stage_error(where + ".directory must be a string");
        const auto name = settings.value("directory", string("resources"));
        if (!safe_resource(name)) stage_error(where + ".directory must be a nonempty relative child directory");
        std::set<string> selected;
        std::function<void(const string&)> collect = [&](const string &dependency) {
            const auto found = plan.nodes.find(dependency);
            if (found == plan.nodes.end()) stage_error(where + " has an unavailable target dependency: " + dependency);
            if (found->second.is_host || !selected.insert(dependency).second) return;
            for (const auto &child : found->second.deps) collect(child);
        };
        collect(id);
        Json outputs = Json::array();
        for (const auto &output : declared.at("outputs"))
            if (output.at("role") == "target" && selected.contains(output.at("consumer").get<string>()))
                outputs.push_back(output);
        Json request{{"application", id}, {"component", node.alias},
            {"package", node.cfg.value("name", string{})}, {"target", plan.target.id},
            {"role", "target"}, {"requestedDirectory", name}, {"outputs", std::move(outputs)},
            {"state", "awaiting-linked-output"}};
        const auto product = products.find(id);
        if (product != products.end() && !product->second.empty()) {
            const auto executable = std::filesystem::absolute(product->second).lexically_normal();
            const auto destination = (executable.parent_path()/path(name)).lexically_normal();
            for (const auto &previous : destinations)
                if (folded(u8(previous)) == folded(u8(destination)) || inside(previous, destination) || inside(destination, previous))
                    stage_error("target applications declare overlapping managed resource directories: " + u8(destination));
            destinations.push_back(destination);
            request["executable"] = u8(executable);
            request["directory"] = u8(destination);
            request["state"] = "planned";
        }
        applications.push_back(std::move(request));
    }
    return {{"format", "cx-native-resource-stages-plan/1"}, {"target", plan.target.id},
        {"scope", "target-application-dependency-closure"}, {"applications", std::move(applications)}};
}

Json stage_native_app_resources(const Plan &plan, const std::map<string, Path> &products) {
    const auto requests = native_resource_stage_requests(plan, products);
    if (requests.at("applications").empty()) return Json::object();
    Json result{{"format", "cx-native-resource-stages/1"}, {"target", plan.target.id}, {"ok", true},
        {"scope", requests.at("scope")}, {"applications", Json::array()}};
    for (const auto &request : requests.at("applications")) {
        auto row = request;
        try {
            if (!request.contains("directory")) stage_error("app resource staging requires its actual linked output: " + request.at("application").get<string>());
            const auto copied = stage_declared_resources(plan, request, path(request.at("directory").get<string>()));
            row["stage"] = copied; row["state"] = "committed";
            result["applications"].push_back(std::move(row));
        } catch (const std::exception &error) {
            row["state"] = "failed"; row["error"] = error.what();
            result["applications"].push_back(std::move(row)); result["ok"] = false;
            internal::Failure failure("native-resource-stage", string("application resource staging failed: ") + error.what());
            failure.evidence = {{"resourceStaging", result}};
            throw failure;
        }
    }
    return result;
}

} // namespace cx
