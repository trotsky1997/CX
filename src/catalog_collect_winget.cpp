// SPDX-License-Identifier: Apache-2.0
#include "catalog_collect.hpp"
#include "conan.hpp"
#include "catalog_winget_platform_variants.hpp"
#include "catalog_winget_yaml_document.hpp"

#include <algorithm>
#include <cctype>
#include <stdexcept>
#include <string>
#include <vector>

namespace cx::upstream_native {
namespace {

string lower_copy(string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return value;
}

string leaf(const string& path) {
    const auto pos = path.find_last_of('/');
    return pos == string::npos ? path : path.substr(pos + 1);
}

string parent(const string& path) {
    const auto pos = path.find_last_of('/');
    return pos == string::npos ? string{} : path.substr(0, pos);
}

string value(const Json& object, const char* key) {
    if (!object.is_object()) return {};
    const auto it = object.find(key);
    return it != object.end() && it->is_string() ? it->get<string>() : string{};
}

Json array_or_empty(const Json& object, const char* key) {
    if (!object.is_object()) return Json::array();
    const auto it = object.find(key);
    return it != object.end() && it->is_array() ? *it : Json::array();
}

struct VersionFiles {
    string id;
    string version;
    string version_path;
    string installer_path;
    std::vector<string> locale_paths;
    bool ambiguous = false;
};

// Accept both <publisher>.<package> and <publisher>/<package>/... .
// The filename is checked separately against the ID derived from the directory.
bool manifest_directory(const string& path, string& id, string& version) {
    if (!path.starts_with("manifests/")) return false;
    std::vector<string> parts;
    std::size_t start = 0;
    while (start < path.size()) {
        const auto end = path.find('/', start);
        auto part = path.substr(start, end == string::npos ? string::npos : end - start);
        if (part.empty() || part == "." || part == ".." || part.find('\\') != string::npos)
            return false;
        parts.push_back(std::move(part));
        if (end == string::npos) break;
        start = end + 1;
    }
    // manifests / letter / ID or ID segments / version / filename
    if (parts.size() < 5 || parts[0] != "manifests" || parts[1].size() != 1)
        return false;
    id.clear();
    for (std::size_t i = 2; i + 2 < parts.size(); ++i) {
        if (!id.empty()) id += '.';
        id += parts[i];
    }
    version = parts[parts.size() - 2];
    return !id.empty() && lower_copy(id.substr(0, 1)) == lower_copy(parts[1]);
}

Json dependencies(const Json& installer) {
    Json result = Json::array();
    if (!installer.is_object()) return result;
    const auto it = installer.find("Dependencies");
    if (it == installer.end() || !it->is_object()) return result;
    for (const auto& dep : array_or_empty(*it, "PackageDependencies")) {
        const auto id = value(dep, "PackageIdentifier");
        if (id.empty()) continue;
        Json edge = {{"name", id}, {"role", "runtime"}};
        const auto minimum = value(dep, "MinimumVersion");
        if (!minimum.empty()) edge["version"] = ">=" + minimum;
        result.push_back(std::move(edge));
    }
    return result;
}

void merge_dependencies(Json& into, const Json& from) {
    for (const auto& edge : dependencies(from)) into.push_back(edge);
}

void unique_dependencies(Json& deps) {
    std::sort(deps.begin(), deps.end(), [](const Json& a, const Json& b) {
        return a.dump() < b.dump();
    });
    deps.erase(std::unique(deps.begin(), deps.end()), deps.end());
}

} // namespace

CollectionResult collect_winget(const CollectionInput& input, const Bounds& bounds) {
    CollectionBuilder builder(input, "winget", bounds);
    std::map<string, VersionFiles> versions;

    // Only supplied documents are considered. No URLs or installer instructions are followed.
    for (const auto& [path, body] : input.documents) {
        (void)body;
        if (!path.ends_with(".yaml")) continue;
        string id, version;
        if (!manifest_directory(path, id, version)) continue;
        const auto filename = lower_copy(leaf(path));
        const auto folded_id = lower_copy(id);
        const bool is_version = filename == folded_id + ".yaml";
        const bool is_installer = filename == folded_id + ".installer.yaml";
        const auto locale_prefix = folded_id + ".locale.";
        const bool is_locale = filename.starts_with(locale_prefix) &&
                               filename.size() > locale_prefix.size() + 5;
        if (!is_version && !is_installer && !is_locale) continue;
        auto& files = versions[parent(path)];
        files.id = id;
        files.version = version;
        if (is_version || is_installer) {
            auto& slot = is_version ? files.version_path : files.installer_path;
            if (!slot.empty()) {
                files.ambiguous = true;
                builder.issue(path, "ambiguous_manifest", "Multiple documents for the same manifest role");
            } else slot = path;
        } else files.locale_paths.push_back(path);
    }

    auto parse_document = [&](const string& path, Json& document) {
        try {
            document = parse_winget_manifest_document(input.documents.at(path), bounds);
            if (!document.is_object()) {
                builder.issue(path, "malformed_manifest", "Manifest must be a mapping");
                return false;
            }
            return true;
        } catch (const std::invalid_argument& e) {
            builder.issue(path, "malformed_manifest", e.what());
        } catch (const std::length_error& e) {
            builder.issue(path, "manifest_limit", e.what());
        }
        return false;
    };

    for (const auto& [version_dir, files] : versions) {
        if (files.ambiguous) continue;
        if (files.version_path.empty()) {
            builder.issue(version_dir, "missing_manifest", "Missing version manifest");
            continue;
        }

        Json base = Json::object();
        string raw_id, raw_version;
        auto read_family = [&](const string& path, Json& doc, const char* expected_type) {
            if (!parse_document(path, doc)) return false;
            const auto id = value(doc, "PackageIdentifier");
            const auto version = value(doc, "PackageVersion");
            if (id.empty() || version.empty() || lower_copy(id) != lower_copy(files.id) ||
                version != files.version || (!raw_id.empty() && (id != raw_id || version != raw_version))) {
                builder.issue(path, "manifest_identity_mismatch", "Missing or mismatched package identifier or version");
                return false;
            }
            const auto type = value(doc, "ManifestType");
            if (!type.empty() && type != expected_type &&
                !(string(expected_type) == "version" && type == "singleton") &&
                !(string(expected_type) == "locale" && type == "defaultLocale")) {
                builder.issue(path, "manifest_type_mismatch", "Manifest type does not match its filename");
                return false;
            }
            if (raw_id.empty()) {
                raw_id = id;
                raw_version = version;
            }
            return true;
        };
        if (!read_family(files.version_path, base, "version")) continue;
        const bool singleton = value(base, "ManifestType") == "singleton";
        const string installer_path = singleton ? files.version_path : files.installer_path;
        if (!singleton && files.installer_path.empty())
            builder.issue(version_dir, "missing_manifest", "Missing installer manifest");
        if (!files.installer_path.empty()) {
            Json installer_doc;
            if (!read_family(files.installer_path, installer_doc, "installer")) continue;
            if (!singleton) base.update(installer_doc);
        }

        Json locales = Json::array();
        bool valid_family = true;
        bool has_default_locale = false;
        // A singleton carries its default locale in the same document.
        auto default_locale = value(base, "DefaultLocale");
        if (singleton) {
            if (default_locale.empty()) default_locale = value(base, "PackageLocale");
            const auto locale_name = value(base, "PackageLocale");
            if (!locale_name.empty()) {
                if (!default_locale.empty() && lower_copy(locale_name) != lower_copy(default_locale)) {
                    builder.issue(files.version_path, "manifest_locale_mismatch", "Singleton package locale does not match DefaultLocale");
                    valid_family = false;
                } else {
                    has_default_locale = true;
                    locales.push_back({{"path", files.version_path}, {"locale", locale_name}, {"document", base}});
                }
            }
        }
        for (const auto& locale_path : files.locale_paths) {
            Json locale;
            if (!read_family(locale_path, locale, "locale")) {
                valid_family = false;
                continue;
            }
            const auto locale_name = value(locale, "PackageLocale");
            const auto filename = lower_copy(leaf(locale_path));
            if (locale_name.empty() || filename != lower_copy(files.id + ".locale." + locale_name + ".yaml")) {
                builder.issue(locale_path, "manifest_locale_mismatch", "Missing or mismatched package locale");
                valid_family = false;
                continue;
            }
            if (value(locale, "ManifestType") == "defaultLocale" &&
                !default_locale.empty() && lower_copy(locale_name) != lower_copy(default_locale)) {
                builder.issue(locale_path, "manifest_locale_mismatch", "Default locale manifest does not match DefaultLocale");
                valid_family = false;
                continue;
            }
            if (lower_copy(locale_name) == lower_copy(default_locale)) has_default_locale = true;
            locales.push_back({{"path", locale_path}, {"locale", locale_name}, {"document", locale}});
        }
        if (!default_locale.empty() && !has_default_locale)
            builder.issue(version_dir, "missing_manifest", "Missing default locale manifest");
        if (!valid_family) continue;

        Json installers = array_or_empty(base, "Installers");
        Json deps = Json::array();
        Json effective_installers = Json::array();
        for (const auto& installer : installers) {
            if (!installer.is_object()) {
                builder.issue(installer_path.empty() ? files.version_path : installer_path,
                              "malformed_manifest", "Installer declaration must be a mapping");
                continue;
            }
            auto effective = base;
            effective.erase("Installers");
            effective.update(installer);
            merge_dependencies(deps, effective);
            effective_installers.push_back(std::move(effective));
        }
        unique_dependencies(deps);
        Json metadata = {
            {"packageIdentifier", raw_id},
            {"packageVersion", raw_version},
            {"defaultLocale", default_locale},
            {"versionManifest", files.version_path},
            {"installerManifest", installer_path},
            {"localeManifests", locales},
            {"installers", installers},
            {"installerFileStatus", installer_path.empty() ? "absent" : "present"},
            {"installerDeclarationsStatus", installers.empty() ? "none" : "present"}
        };
        const auto platform_variants = normalize_winget_platform_variants(effective_installers, raw_id, raw_version);
        metadata["platformVariants"] = platform_variants;
        Json revision = {{"manifestDirectory", version_dir}};
        auto emit = [&](const Json& variant, const Json& selected_dependencies, std::size_t index) {
            auto declaration = metadata;
            if (!platform_variants.empty()) declaration["selectedInstallerIndex"] = index;
            const auto native = raw_id + "@" + raw_version +
                (platform_variants.size() > 1 ? "#installer:" + std::to_string(index) : string{});
            const auto name = value(base, "PackageName");
            builder.add(name.empty() ? raw_id : name, raw_version, native, revision, variant,
                        selected_dependencies, std::move(declaration), files.version_path);
        };
        if (platform_variants.empty()) {
            emit({{"installers", installers}, {"locales", locales}}, deps, 0);
        } else {
            for (std::size_t index = 0; index < platform_variants.size(); ++index) {
                Json selected = Json::array();
                const auto& variant = platform_variants[index];
                merge_dependencies(selected, variant.at("installer"));
                unique_dependencies(selected);
                emit({{"installers", Json::array({variant.at("installer")})},
                      {"locales", locales}}, selected, index);
            }
        }
    }
    return builder.finish("supplied-manifests");
}

} // namespace cx::upstream_native
