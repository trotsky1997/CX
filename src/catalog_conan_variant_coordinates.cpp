// SPDX-License-Identifier: Apache-2.0
#include "catalog_conan_variant_coordinates.hpp"

#include <map>
#include <utility>

namespace cx::upstream_native {
namespace {

struct Entry {
    ConanRevisionCoordinates coordinates;
    string reference;
    string source_path;
    bool package = false;
    Json observations = Json::array();
};

Json value_or(const Json& object, const char* key, const Json& fallback) {
    if (!object.is_object() || !object.contains(key)) return fallback;
    return object[key];
}

bool string_field(const Json& object, const char* key, string& value) {
    if (!object.is_object() || !object.contains(key) || !object[key].is_string())
        return false;
    value = object[key].get<string>();
    return !value.empty();
}

bool coordinate_part(const string& value) {
    return !value.empty() && value.find_first_of(":#@/ \t\r\n") == string::npos;
}

// Reuse the package reference parser for the recipe prefix as well. The
// temporary suffix is never included in an emitted reference or record.
bool recipe_coordinates(const string& reference, ConanRevisionCoordinates& result) {
    if (reference.find(':') != string::npos || reference.find('#') == string::npos)
        return false;
    return parse_conan_revision_coordinates(reference + ":placeholder#placeholder",
                                           Json::object(), Json::object(), result);
}

Json observation(const string& path, const Json& object, const string& reference) {
    return Json{{"source_path", path}, {"reference", reference},
                {"metadata", value_or(object, "metadata", Json::object())},
                {"requires", value_or(object, "requires", Json::array())},
                {"settings", value_or(object, "settings", Json::object())},
                {"options", value_or(object, "options", Json::object())}};
}

} // namespace

CollectionResult collect_conan_variant_coordinates(const CollectionInput& input,
                                                    const Bounds& bounds) {
    CollectionBuilder out(input, "conan", bounds);
    std::map<string, Entry> entries;

    auto ingest_recipe = [&](const Json& recipe, const string& path) {
        string reference;
        ConanRevisionCoordinates coordinates;
        if (!string_field(recipe, "reference", reference) ||
            !recipe_coordinates(reference, coordinates)) {
            out.issue(path, "invalid_recipe_reference", "Expected a recipe reference with an explicit revision.");
            return;
        }

        auto& recipe_entry = entries[reference];
        if (recipe_entry.reference.empty()) {
            recipe_entry.coordinates = coordinates;
            recipe_entry.reference = reference;
            recipe_entry.source_path = path;
        }
        recipe_entry.observations.push_back(observation(path, recipe, reference));

        if (!recipe.contains("packages")) return;
        const auto& packages = recipe["packages"];
        if (!packages.is_array()) {
            out.issue(path, "invalid_packages", "Expected a packages array.");
            return;
        }
        for (const auto& package : packages) {
            string id, revision;
            if (!string_field(package, "package_id", id) ||
                !string_field(package, "package_revision", revision) ||
                !coordinate_part(id) || !coordinate_part(revision)) {
                out.issue(path, "invalid_package_reference", "Expected explicit package_id and package_revision coordinates.");
                continue;
            }
            const string package_reference = reference + ":" + id + "#" + revision;
            const Json settings = value_or(package, "settings", Json::object());
            const Json options = value_or(package, "options", Json::object());
            ConanRevisionCoordinates parsed;
            if (!settings.is_object() || !options.is_object() ||
                !parse_conan_revision_coordinates(package_reference, settings, options, parsed)) {
                out.issue(path, "invalid_package_coordinates", "Could not parse package coordinates or declared settings/options.");
                continue;
            }
            auto& entry = entries[package_reference];
            if (entry.reference.empty()) {
                entry.coordinates = std::move(parsed);
                entry.reference = package_reference;
                entry.source_path = path;
                entry.package = true;
            }
            entry.observations.push_back(observation(path, package, package_reference));
        }
    };

    for (const auto& document : input.documents) {
        const string& path = document.first;
        const Json page = out.json_document(path);
        if (page.is_null()) continue;
        if (!page.is_object()) {
            out.issue(path, "invalid_export_page", "Expected a recipe object or a recipes array.");
            continue;
        }
        if (page.contains("recipes")) {
            if (!page["recipes"].is_array()) {
                out.issue(path, "invalid_export_page", "Expected a recipes array.");
                continue;
            }
            for (const auto& recipe : page["recipes"]) ingest_recipe(recipe, path);
        } else {
            ingest_recipe(page, path);
        }
    }

    for (const auto& item : entries) {
        const Entry& entry = item.second;
        const auto& c = entry.coordinates;
        Json revision = {{"recipe_revision", c.recipe_revision}};
        Json variant = {{"kind", entry.package ? "package" : "recipe"}};
        if (entry.package) {
            revision["package_revision"] = c.package_revision;
            revision["package_id"] = c.package_id;
            variant["platforms"] = c.platforms;
            variant["variants"] = c.variants;
        }
        Json metadata = {{"reference", entry.reference}, {"user", c.user},
                         {"channel", c.channel}, {"observations", entry.observations},
                         {"history_complete", false}};
        // Keep requirements from every observation in the native metadata.
        // Also expose explicit string requirements through the catalog's
        // dependency descriptions, retaining their full original references.
        Json dependencies = Json::array();
        for (const auto& obs : entry.observations) {
            const Json& requirements = obs["requires"];
            if (!requirements.is_array()) continue;
            for (const auto& requirement : requirements) {
                if (!requirement.is_string()) continue;
                const string ref = requirement.get<string>();
                const auto slash = ref.find('/');
                if (slash == string::npos || slash == 0) continue;
                dependencies.push_back(Json{{"name", ref.substr(0, slash)},
                                            {"requirement", ref.substr(slash + 1)},
                                            {"role", "requires"}});
            }
        }
        out.add(c.name, c.version, entry.reference, revision, variant,
                dependencies, metadata, entry.source_path);
    }
    return out.finish("supplied Conan revision and package observations", false);
}

} // namespace cx::upstream_native
