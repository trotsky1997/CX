// SPDX-License-Identifier: Apache-2.0
#include "catalog_conda_multi_platform.hpp"
#include "catalog_conda_repodata_incremental.hpp"

#include <algorithm>
#include <stdexcept>

namespace cx::upstream_native {
namespace {

void require_subdir(const string& subdir) {
    if (subdir.empty() || subdir == "." || subdir == ".." ||
        subdir.find_first_of("/\\:") != string::npos)
        throw std::invalid_argument("invalid conda subdir");
}

void require_document(const Json& document) {
    if (!document.is_object())
        throw std::invalid_argument("repodata must be an object");
    for (const char* section : {"packages", "packages.conda"}) {
        const auto it = document.find(section);
        if (it == document.end() || !it->is_object())
            throw std::invalid_argument("repodata requires package sections");
    }
    const auto removed = document.find("removed");
    if (removed != document.end()) {
        if (!removed->is_array())
            throw std::invalid_argument("removed must be an array");
        for (const auto& filename : *removed)
            if (!filename.is_string())
                throw std::invalid_argument("removed filename must be a string");
    }
}

void erase_removed(Json& document, const string& filename) {
    if (!document.contains("removed")) return;
    auto& removed = document["removed"];
    removed.erase(std::remove(removed.begin(), removed.end(), Json(filename)), removed.end());
}

void record_removed(Json& document, const string& filename) {
    if (!document.contains("removed")) document["removed"] = Json::array();
    auto& removed = document["removed"];
    if (std::find(removed.begin(), removed.end(), Json(filename)) == removed.end())
        removed.push_back(filename);
}

} // namespace

void CondaMultiPlatformCatalog::set_repodata(const string& subdir, const Json& repodata) {
    require_subdir(subdir);
    require_document(repodata);
    documents_[subdir] = repodata;
}

void CondaMultiPlatformCatalog::apply_incremental(const string& subdir, const Json& patch) {
    require_subdir(subdir);
    const auto it = documents_.find(subdir);
    if (it == documents_.end()) throw std::out_of_range("unknown conda subdir");

    // The existing patcher validates operations and applies them transactionally.
    Json next = apply_conda_repodata_incremental(it->second, patch);
    for (const auto& operation : patch.at("operations")) {
        const string op = operation.at("op").get<string>();
        const string filename = operation.at("filename").get<string>();
        if (op == "remove") record_removed(next, filename);
        else if (op == "add") erase_removed(next, filename);
    }
    it->second = std::move(next);
}

Json CondaMultiPlatformCatalog::repodata(const string& subdir) const {
    return documents_.at(subdir);
}

CollectionResult CondaMultiPlatformCatalog::collect(const string& registry,
                                                  const string& snapshot,
                                                  const Bounds& bounds) const {
    CollectionInput input;
    input.registry = registry;
    input.snapshot = snapshot;
    for (const auto& entry : documents_) {
        Json active = entry.second;
        // A filename explicitly withdrawn in this subdir must not be emitted
        // as an active record even if it also occurs in a package section.
        if (active.contains("removed")) {
            for (const auto& item : active.at("removed")) {
                const string filename = item.get<string>();
                active["packages"].erase(filename);
                active["packages.conda"].erase(filename);
            }
        }
        input.documents.emplace(entry.first + "/repodata.json", active.dump());
    }
    return collect_conda(input, bounds);
}

Json CondaMultiPlatformCatalog::removed() const {
    Json result = Json::array();
    for (const auto& entry : documents_) {
        if (!entry.second.contains("removed")) continue;
        std::set<string> seen;
        for (const auto& item : entry.second.at("removed")) {
            const string filename = item.get<string>();
            if (seen.insert(filename).second)
                result.push_back(Json{{"subdir", entry.first}, {"filename", filename}});
        }
    }
    return result;
}

} // namespace cx::upstream_native
