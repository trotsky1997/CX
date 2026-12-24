// SPDX-License-Identifier: Apache-2.0
#include "catalog_conan_package_revisions.hpp"

#include <cctype>

namespace cx::upstream_native {
namespace {

bool component(const string& s) {
    if (s.empty()) return false;
    for (unsigned char c : s)
        if (std::isspace(c) || c == '/' || c == '@' || c == ':' || c == '#') return false;
    return true;
}

struct Recipe {
    string name, version, user, channel, revision;
};

bool parse_recipe(const string& ref, Recipe& r) {
    const auto hash = ref.find('#');
    if (hash == string::npos) return false;
    r.revision = ref.substr(hash + 1);
    if (!component(r.revision)) return false;
    const string base = ref.substr(0, hash);
    const auto at = base.find('@');
    const string nv = base.substr(0, at);
    const auto slash = nv.find('/');
    if (slash == string::npos) return false;
    r.name = nv.substr(0, slash);
    r.version = nv.substr(slash + 1);
    if (!component(r.name) || !component(r.version)) return false;
    if (at != string::npos) {
        const string uc = base.substr(at + 1);
        const auto sep = uc.find('/');
        if (sep == string::npos) return false;
        r.user = uc.substr(0, sep);
        r.channel = uc.substr(sep + 1);
        if (!component(r.user) || !component(r.channel)) return false;
    }
    return true;
}

bool valid_optional_object(const Json& j, const char* key) {
    return !j.contains(key) || j[key].is_object();
}

bool valid_requires(const Json& j) {
    if (!j.contains("requires")) return true;
    if (!j["requires"].is_array()) return false;
    for (const auto& dep : j["requires"])
        if (!dep.is_string() || dep.get<string>().empty()) return false;
    return true;
}

Json dependencies(const Json& binary) {
    Json out = Json::array();
    if (!binary.contains("requires")) return out;
    for (const auto& dep : binary["requires"]) {
        const string ref = dep.get<string>();
        const auto slash = ref.find('/');
        const string name = ref.substr(0, slash);
        out.push_back(Json{{"name", name}, {"requirement", ref}, {"role", "requires"}});
    }
    return out;
}

Json object_or_empty(const Json& j, const char* key) {
    return j.contains(key) ? j[key] : Json::object();
}

} // namespace

CollectionResult collect_conan_package_revisions(const CollectionInput& input, const Bounds& bounds) {
    CollectionBuilder builder(input, "conan", bounds);
    for (const auto& entry : input.documents) {
        const string& path = entry.first;
        const Json doc = builder.json_document(path);
        if (!doc.is_object() || !doc.contains("reference") || !doc["reference"].is_string() ||
            !doc.contains("packages") || !doc["packages"].is_array() ||
            !valid_optional_object(doc, "metadata") || !valid_requires(doc)) {
            builder.issue(path, "invalid_recipe", "Expected a recipe reference, packages array and valid recipe metadata.");
            continue;
        }
        const string reference = doc["reference"].get<string>();
        Recipe recipe;
        if (!parse_recipe(reference, recipe)) {
            builder.issue(path, "invalid_reference", "Expected name/version[@user/channel]#recipe_revision.");
            continue;
        }
        for (const auto& binary : doc["packages"]) {
            if (!binary.is_object() || !binary.contains("package_id") || !binary["package_id"].is_string() ||
                !binary.contains("package_revision") || !binary["package_revision"].is_string() ||
                !valid_optional_object(binary, "settings") || !valid_optional_object(binary, "options") ||
                !valid_optional_object(binary, "metadata") || !valid_requires(binary)) {
                builder.issue(path, "invalid_package", "Expected package ID, package revision and valid binary metadata.");
                continue;
            }
            const string id = binary["package_id"].get<string>();
            const string revision = binary["package_revision"].get<string>();
            if (!component(id) || !component(revision)) {
                builder.issue(path, "invalid_package", "Invalid package ID or package revision.");
                continue;
            }
            const string native_id = reference + ":" + id + "#" + revision;
            const Json settings = object_or_empty(binary, "settings");
            const Json options = object_or_empty(binary, "options");
            Json revision_info = {{"recipe_revision", recipe.revision}, {"package_id", id},
                                  {"package_revision", revision}};
            Json variant = {{"settings", settings}, {"options", options}};
            Json recipe_info = {{"reference", reference}, {"user", recipe.user}, {"channel", recipe.channel},
                                {"metadata", object_or_empty(doc, "metadata")},
                                {"requires", doc.contains("requires") ? doc["requires"] : Json::array()}};
            Json binary_info = {{"package_id", id}, {"package_revision", revision},
                                {"metadata", object_or_empty(binary, "metadata")},
                                {"requires", binary.contains("requires") ? binary["requires"] : Json::array()}};
            Json metadata = {{"recipe", recipe_info}, {"binary", binary_info}};
            builder.add(recipe.name, recipe.version, native_id, revision_info, variant,
                        dependencies(binary), metadata, path);
        }
    }
    return builder.finish("explicitly supplied Conan package revisions");
}

} // namespace cx::upstream_native
