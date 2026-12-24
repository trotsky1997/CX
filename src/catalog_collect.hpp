// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "native_catalog.hpp"
#include <map>
#include <set>
#include <string_view>

namespace cx::upstream_native {

struct CollectionInput {
    string registry;
    string snapshot;
    // Logical paths in an explicitly supplied source snapshot. No adapter
    // fetches remote resources or executes packaging/install recipes.
    std::map<string, string> documents;
    Json metadata_inputs = Json::array();
};

struct CollectionResult {
    Json records = Json::array();
    Json coverage = Json::object();
    Json issues = Json::array();
};

class CollectionBuilder {
    const CollectionInput& input_;
    Bounds bounds_;
    string provider_;
    CollectionResult output_;
    std::set<string> ids_;
    std::size_t emitted_bytes_ = 0;
public:
    CollectionBuilder(const CollectionInput&, string provider, const Bounds&);
    const CollectionInput& input() const noexcept { return input_; }
    Json json_document(const string& relative);
    void issue(const string& relative, const string& code, const string& message);
    // Metadata is provider-native. Each record carries a stable native id.
    // Dependencies are explicit descriptions with names, requirements and roles.
    void add(string name, string version, string native_id, Json revision,
             Json variant, Json dependencies, Json metadata, const string& source_path);
    CollectionResult finish(string scope, bool history_available = false);
};

Json collect_catalog_snapshot(const Json& request);

CollectionResult collect_vcpkg(const CollectionInput&, const Bounds& = {});
CollectionResult collect_bcr(const CollectionInput&, const Bounds& = {});
CollectionResult collect_xmake(const CollectionInput&, const Bounds& = {});
CollectionResult collect_conan(const CollectionInput&, const Bounds& = {});
CollectionResult collect_homebrew(const CollectionInput&, const Bounds& = {});
CollectionResult collect_conda(const CollectionInput&, const Bounds& = {});
CollectionResult collect_winget(const CollectionInput&, const Bounds& = {});
CollectionResult collect_chocolatey(const CollectionInput&, const Bounds& = {});
CollectionResult collect_scoop(const CollectionInput&, const Bounds& = {});
CollectionResult collect_git(const CollectionInput&, const Bounds& = {});

} // namespace cx::upstream_native
