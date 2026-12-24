// SPDX-License-Identifier: Apache-2.0
#include "catalog_homebrew_cask_coordinates.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <set>
#include <string>

namespace cx::upstream_native {
namespace {

bool has(const Json& value, const char* key) {
    return value.is_object() && value.contains(key) && !value.at(key).is_null();
}

string str(const Json& value) {
    return value.is_string() ? value.get<string>() : string{};
}

string field(const Json& value, const char* key) {
    return has(value, key) ? str(value.at(key)) : string{};
}

string lower(string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return value;
}

string slug(string value) {
    for (char& c : value) {
        const auto u = static_cast<unsigned char>(c);
        if (!std::isalnum(u) && c != '-' && c != '_' && c != '.' && c != '@') c = '-';
    }
    return value;
}

Json dependencies(const Json& cask) {
    Json out = Json::array();
    if (!has(cask, "depends_on") || !cask.at("depends_on").is_object()) return out;
    for (auto it = cask.at("depends_on").begin(); it != cask.at("depends_on").end(); ++it)
        out.push_back(Json{{"name", it.key()}, {"requirement", it.value()}, {"role", "cask"}});
    return out;
}

void add_axis_variants(const Json& value, const string& axis, std::map<string, Json>& variants) {
    if (!value.is_object()) return;
    for (auto it = value.begin(); it != value.end(); ++it) {
        const string key = it.key();
        auto& fields = variants[key];
        if (!fields.is_object()) fields = Json::object();
        fields[axis] = key;
        if (it.value().is_object()) {
            for (auto attr = it.value().begin(); attr != it.value().end(); ++attr)
                fields[attr.key()] = attr.value();
        }
    }
}

std::vector<HomebrewCaskVariant> variants_for(const Json& cask) {
    std::map<string, Json> collected;
    if (has(cask, "variations") && cask.at("variations").is_object()) {
        const Json& variations = cask.at("variations");
        add_axis_variants(variations, "variation", collected);
        // Some exported cask documents expose the axes separately.
        for (const char* axis : {"arch", "os"})
            if (has(variations, axis) && variations.at(axis).is_object())
                add_axis_variants(variations.at(axis), axis, collected);
    }
    std::vector<HomebrewCaskVariant> out;
    for (auto& item : collected) {
        HomebrewCaskVariant variant;
        variant.fields = item.second;
        variant.os = normalize_homebrew_cask_os(field(item.second, "os"));
        variant.arch = normalize_homebrew_cask_arch(
            field(item.second, "arch").empty() ? item.first : field(item.second, "arch"));
        if (variant.os.empty()) {
            const string k = lower(item.first);
            if (k.find("ventura") != string::npos || k.find("sonoma") != string::npos ||
                k.find("sequoia") != string::npos || k.find("monterey") != string::npos)
                variant.os = "macos";
            else if (k.find("linux") != string::npos) variant.os = "linux";
        }
        out.push_back(std::move(variant));
    }
    return out;
}

Json status_for(const Json& cask) {
    Json status = Json::object();
    for (const char* key : {"disabled", "deprecated", "tap", "availability"})
        if (has(cask, key)) status[key] = cask.at(key);
    return status;
}

} // namespace

string normalize_homebrew_cask_arch(const string& value) {
    const string v = lower(value);
    if (v == "arm" || v == "arm64" || v == "aarch64" || v == "arm64e") return "arm64";
    if (v == "x86_64" || v == "x86-64" || v == "amd64" || v == "intel" || v == "x64") return "x86_64";
    if (v == "universal" || v == "all") return "universal";
    return value;
}

string normalize_homebrew_cask_os(const string& value) {
    const string v = lower(value);
    if (v == "mac" || v == "macos" || v == "darwin" || v == "osx" || v == "macosx") return "macos";
    if (v == "linux" || v == "linuxbrew") return "linux";
    if (v == "windows" || v == "win") return "windows";
    return value;
}

string normalize_homebrew_cask_token(const string& value) {
    return slug(value);
}

HomebrewCaskImport import_homebrew_casks(const string& registry,
                                         const std::vector<HomebrewCaskDocument>& documents,
                                         std::size_t history_limit) {
    HomebrewCaskImport result;
    result.history_limit = history_limit;
    for (const auto& document : documents) {
        if (!document.cask.is_object()) {
            result.issues.push_back(Json{{"source", document.source}, {"code", "invalid_cask"}});
            continue;
        }
        const Json& cask = document.cask;
        const string token = field(cask, "token").empty() ? field(cask, "name") : field(cask, "token");
        const string current = field(cask, "version");
        if (token.empty() || current.empty()) {
            result.issues.push_back(Json{{"source", document.source}, {"code", "missing_cask_identity"}});
            continue;
        }
        const string normalized = normalize_homebrew_cask_token(token);
        HomebrewCaskRelease release;
        release.coordinate = AliasCoordinate{"homebrew", registry, normalized, current, std::nullopt};
        release.source = document.source;
        release.token = token;
        release.version = current;
        release.revision = has(cask, "revision") ? cask.at("revision") : Json(0);
        release.dependencies = dependencies(cask);
        release.status = status_for(cask);
        release.fields = cask;
        release.variants = variants_for(cask);
        result.releases.push_back(std::move(release));

        if (!has(cask, "versions") || !cask.at("versions").is_array()) continue;
        const Json& history = cask.at("versions");
        std::size_t emitted = 0;
        for (const auto& item : history) {
            if (emitted >= history_limit) {
                if (!history.empty()) result.history_truncated = true;
                break;
            }
            const string version = item.is_string() ? item.get<string>() : field(item, "version");
            if (version.empty() || version == current) continue;
            HomebrewCaskRelease historical;
            historical.coordinate = AliasCoordinate{"homebrew", registry, normalized, version, std::nullopt};
            historical.source = document.source;
            historical.token = token;
            historical.version = version;
            historical.revision = item.is_object() && has(item, "revision") ? item.at("revision") : Json(0);
            historical.fields = item.is_object() ? item : Json::object();
            historical.dependencies = dependencies(historical.fields);
            historical.status = status_for(historical.fields);
            historical.variants = variants_for(historical.fields);
            result.releases.push_back(std::move(historical));
            ++emitted;
        }
    }
    return result;
}

} // namespace cx::upstream_native
