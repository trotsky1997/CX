// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "native_catalog.hpp"

#include <string>

namespace cx::upstream_native {

// Parsed form of a Conan package reference:
//   name/version[@user/channel]#recipe_revision:package_id#package_revision
// An omitted user/channel remains empty; a present pair must be complete.
//
// Conan package IDs are opaque identifiers. Platforms and variants therefore
// come only from explicitly declared settings/options supplied by the caller.
struct ConanRevisionCoordinates {
    string name;
    string version;
    string user;
    string channel;
    string recipe_revision;
    string package_id;
    string package_revision;
    Json platforms = Json::array();
    Json variants = Json::object();
};

// Parse a complete package reference and attach any explicitly declared
// platform and variant metadata. Returns false for malformed references and
// leaves `result` unchanged on failure.
bool parse_conan_revision_coordinates(const string& reference,
                                      const Json& declared_settings,
                                      const Json& declared_options,
                                      ConanRevisionCoordinates& result);

} // namespace cx::upstream_native
