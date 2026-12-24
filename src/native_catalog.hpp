#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "cx.hpp"
#include <cstddef>
#include <vector>

namespace cx::upstream_native {
struct Bounds {
    std::size_t max_manifest_bytes = 8u * 1024 * 1024;
    std::size_t max_shard_bytes = 64u * 1024 * 1024;
    std::size_t max_expanded_bytes = 128u * 1024 * 1024;
    std::size_t max_total_bytes = 512u * 1024 * 1024;
    std::size_t max_records = 500000;
    std::size_t max_depth = 64;
};
struct Catalog {
    Path root;
    Json manifest;
    Json records = Json::array();
    Json coverage = Json::object();
    Json issues = Json::array();
};
struct Query {
    string operation = "search";
    string text, name, provider, registry, version, id, role;
    std::size_t limit = 25;
    bool include_package = false;
};
struct StoreOptions { Bounds bounds; bool replace = false; };

Catalog load_catalog(const Path &, const Bounds & = {});
Json query_catalog(const std::vector<Catalog> &, const Query &);
Json import_catalog(const Path &source, const Path &store, const StoreOptions & = {});
std::vector<Path> stored_catalogs(const Path &store, const Strings &selectors = {});
Json inspect_store(const Path &store);
int catalog_command(const Options &);
} // namespace cx::upstream_native
