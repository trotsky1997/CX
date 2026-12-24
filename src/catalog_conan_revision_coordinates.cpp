// SPDX-License-Identifier: Apache-2.0
#include "catalog_conan_revision_coordinates.hpp"

#include <cctype>
#include <string>
#include <utility>

namespace cx::upstream_native {
namespace {

bool valid_component(const string& value) {
    if (value.empty()) return false;
    for (const unsigned char ch : value) {
        if (std::isspace(ch) || ch == '/' || ch == '@' || ch == ':' || ch == '#') return false;
    }
    return true;
}

bool is_nonempty_string(const Json& value) {
    return value.is_string() && !value.get<string>().empty();
}

} // namespace

bool parse_conan_revision_coordinates(const string& reference,
                                      const Json& declared_settings,
                                      const Json& declared_options,
                                      ConanRevisionCoordinates& result) {
    ConanRevisionCoordinates parsed;

    // Split package revision, then package ID, then recipe revision. Revisions
    // are retained verbatim; no normalization or hash interpretation is done.
    const auto package_rev_sep = reference.rfind('#');
    if (package_rev_sep == string::npos || package_rev_sep + 1 == reference.size()) return false;
    const string package_revision = reference.substr(package_rev_sep + 1);
    const string before_package_revision = reference.substr(0, package_rev_sep);

    const auto package_sep = before_package_revision.rfind(':');
    if (package_sep == string::npos || package_sep + 1 == before_package_revision.size()) return false;
    const string package_id = before_package_revision.substr(package_sep + 1);
    const string before_package_id = before_package_revision.substr(0, package_sep);

    const auto recipe_rev_sep = before_package_id.rfind('#');
    if (recipe_rev_sep == string::npos || recipe_rev_sep + 1 == before_package_id.size()) return false;
    const string recipe_revision = before_package_id.substr(recipe_rev_sep + 1);
    const string base = before_package_id.substr(0, recipe_rev_sep);

    const auto at = base.find('@');
    if (at == string::npos || at == 0 || at + 1 == base.size() || base.find('@', at + 1) != string::npos)
        return false;
    const string name_version = base.substr(0, at);
    const string user_channel = base.substr(at + 1);
    const auto slash = name_version.find('/');
    const auto channel_sep = user_channel.find('/');
    if (slash == string::npos || slash == 0 || slash + 1 == name_version.size() ||
        channel_sep == string::npos || channel_sep == 0 || channel_sep + 1 == user_channel.size() ||
        name_version.find('/', slash + 1) != string::npos || user_channel.find('/', channel_sep + 1) != string::npos)
        return false;

    parsed.name = name_version.substr(0, slash);
    parsed.version = name_version.substr(slash + 1); // preserve upstream spelling
    parsed.user = user_channel.substr(0, channel_sep);
    parsed.channel = user_channel.substr(channel_sep + 1);
    parsed.recipe_revision = recipe_revision;
    parsed.package_id = package_id;
    parsed.package_revision = package_revision;
    if (!valid_component(parsed.name) || !valid_component(parsed.version) ||
        !valid_component(parsed.user) || !valid_component(parsed.channel) ||
        !valid_component(parsed.recipe_revision) || !valid_component(parsed.package_id) ||
        !valid_component(parsed.package_revision)) return false;

    // Keep the supplied declarations intact. Conan settings commonly declare
    // OS and architecture; expose those as platform values when present.
    if (declared_settings.is_object()) {
        for (const char* key : {"os", "arch"}) {
            if (declared_settings.contains(key) && is_nonempty_string(declared_settings[key]))
                parsed.platforms.push_back(Json{{"type", key}, {"value", declared_settings[key]}});
        }
    }
    parsed.variants = Json::object();
    if (!declared_settings.is_null()) parsed.variants["settings"] = declared_settings;
    if (!declared_options.is_null()) parsed.variants["options"] = declared_options;

    result = std::move(parsed);
    return true;
}

} // namespace cx::upstream_native
