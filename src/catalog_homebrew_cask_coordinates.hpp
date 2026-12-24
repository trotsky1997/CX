// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "catalog_aliases.hpp"
#include "native_catalog.hpp"

#include <cstddef>
#include <vector>

namespace cx::upstream_native {

// A local cask JSON document supplied by the caller. No file or URL is opened.
struct HomebrewCaskDocument {
    string source;
    Json cask;
};

struct HomebrewCaskVariant {
    // Values are retained from the cask's explicit `variations` key. An empty
    // axis means that the source did not declare that axis.
    string os;
    string arch;
    Json fields = Json::object();
};

struct HomebrewCaskRelease {
    AliasCoordinate coordinate;
    string source;
    string token;
    string version;
    Json revision = 0;
    Json dependencies = Json::array();
    Json status = Json::object();
    Json fields = Json::object();
    std::vector<HomebrewCaskVariant> variants;
};

struct HomebrewCaskImport {
    std::vector<HomebrewCaskRelease> releases;
    Json issues = Json::array();
    std::size_t history_limit = 0;
    bool history_truncated = false;
};

// Extract offline release and platform data from supplied Homebrew cask JSON.
// The current `version` is emitted first. Historical versions are read only
// from the explicit `versions` array, up to history_limit; no history is
// inferred from aliases, URLs, or version strings. `registry` is the caller's
// canonical registry coordinate.
HomebrewCaskImport import_homebrew_casks(const string& registry,
                                         const std::vector<HomebrewCaskDocument>& documents,
                                         std::size_t history_limit = 0);

// Normalize commonly used Homebrew architecture, OS and alias spellings.
// Unknown values are returned unchanged so caller supplied platform values
// remain lossless.
string normalize_homebrew_cask_arch(const string& value);
string normalize_homebrew_cask_os(const string& value);
string normalize_homebrew_cask_token(const string& value);

} // namespace cx::upstream_native
