// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "catalog_shard_plan.hpp"
namespace cx::upstream_native {
struct CatalogPublicationInput {
    Path path;
    Json publication = nullptr;
};
// A publication's contained paths are relative to its own root. Ordinary
// catalog/index/view inputs are returned unchanged, without opening a shard.
CatalogPublicationInput select_catalog_publication(const Path&, const string& snapshot = {}, const Bounds& = {});
Json catalog_publication_info(const Path&, const string& snapshot = {}, const Bounds& = {});
Json publish_catalog_local(const std::vector<Path>& inputs, const Path& destination, const string& snapshot,
                           const ShardPlanOptions& = {}, const Bounds& = {}, const string& compression = "none");
}
