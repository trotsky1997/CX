// SPDX-License-Identifier: Apache-2.0
#include "catalog_collect.hpp"
#include <limits>

namespace cx::upstream_native {

CollectionBuilder::CollectionBuilder(const CollectionInput& input, string provider, const Bounds& bounds)
    : input_(input), bounds_(bounds), provider_(std::move(provider)) {
    if (input.registry.empty() || input.snapshot.empty())
        fail("catalog-collect", "collection requires registry and snapshot identities");
    std::size_t total = 0;
    for (const auto& entry : input.documents) {
        if (entry.second.size() > bounds_.max_shard_bytes ||
            entry.second.size() > bounds_.max_total_bytes - total)
            fail("catalog-collect", "source snapshot exceeds the collection byte limit");
        total += entry.second.size();
    }
}

Json CollectionBuilder::json_document(const string& relative) {
    const auto it = input_.documents.find(relative);
    if (it == input_.documents.end()) {
        issue(relative, "missing-document", "source document was not supplied");
        return {};
    }
    auto result = Json::parse(it->second, nullptr, false);
    if (result.is_discarded()) {
        issue(relative, "invalid-json", "source document is not JSON");
        return {};
    }
    return result;
}

void CollectionBuilder::issue(const string& path, const string& code, const string& message) {
    if (output_.issues.size() >= bounds_.max_records)
        fail("catalog-collect", "collection issue limit exceeded");
    output_.issues.push_back({{"source", path}, {"code", code}, {"message", message}});
}

void CollectionBuilder::add(string name, string version, string native_id, Json revision,
                            Json variant, Json dependencies, Json metadata, const string& source_path) {
    if (name.empty() || version.empty() || native_id.empty()) {
        issue(source_path, "missing-identity", "package name, version and native ID are required");
        return;
    }
    const auto id = provider_ + "/" + input_.registry + "/" + native_id;
    if (!ids_.insert(id).second) {
        issue(source_path, "duplicate-identity", "duplicate source package identity");
        return;
    }
    if (output_.records.size() >= bounds_.max_records)
        fail("catalog-collect", "collection record limit exceeded");
    Json identity{{"provider", provider_}, {"registry", input_.registry}, {"name", name},
                  {"version", version}, {"nativeId", native_id}, {"revision", revision},
                  {"variant", variant}};
    Json package{{"format", "cx-package/1"}, {"name", name}, {"version", version},
                 {"revision", revision}, {"variant", variant}, {"source", nullptr},
                 {"exports", Json::array()}, {"dependencies", dependencies},
                 {"metadata", std::move(metadata)}};
    Json record{{"format", "cx-upstream-record/1"}, {"id", id}, {"identity", identity},
                {"capability", "metadata-only"},
                {"observed", {{"snapshot", input_.snapshot}, {"sourcePath", source_path},
                              {"metadataOnly", true}, {"resolverAuthorized", false}}},
                {"package", std::move(package)}};
    const auto bytes = record.dump().size();
    if (bytes > bounds_.max_total_bytes - emitted_bytes_)
        fail("catalog-collect", "collected metadata exceeds the byte limit");
    emitted_bytes_ += bytes;
    output_.records.push_back(std::move(record));
}

CollectionResult CollectionBuilder::finish(string scope, bool history_available) {
    output_.coverage = {{"provider", provider_}, {"registry", input_.registry},
        {"snapshot", input_.snapshot}, {"scope", std::move(scope)},
        {"documents", input_.documents.size()}, {"records", output_.records.size()},
        {"issues", output_.issues.size()}, {"historyAvailable", history_available},
        {"inputScopeOnly", true}, {"completeForInput", output_.issues.empty()}};
    if (!input_.metadata_inputs.empty()) output_.coverage["metadataInputs"] = input_.metadata_inputs;
    return std::move(output_);
}

} // namespace cx::upstream_native
