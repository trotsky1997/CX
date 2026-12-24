// SPDX-License-Identifier: Apache-2.0
#include "../src/catalog_history.hpp"
#include <cassert>

using namespace cx::upstream_native;

namespace {
Json record(const string& id, const string& provider, const string& registry,
            const string& name, const string& version, const string& revision) {
    Json identity{{"provider", provider}, {"registry", registry}, {"name", name},
                  {"version", version}, {"nativeId", name}, {"revision", revision},
                  {"variant", nullptr}};
    return {{"format", "cx-upstream-record/1"}, {"id", id}, {"identity", identity},
            {"capability", "metadata-only"},
            {"observed", {{"snapshot", version}, {"sourcePath", name + ".json"},
                           {"metadataOnly", true}, {"resolverAuthorized", false}}},
            {"package", {{"format", "cx-package/1"}, {"name", name}, {"version", version},
                          {"revision", revision}, {"variant", nullptr}, {"source", nullptr},
                          {"exports", Json::array()}, {"dependencies", Json::array()},
                          {"metadata", Json::object()}}}};
}

CollectionHistoryObservation observation(string scope, string time, bool complete,
                                         string registry, std::vector<Json> records) {
    CollectionResult result;
    result.records = Json::array();
    for (auto& item : records) result.records.push_back(std::move(item));
    result.coverage = {{"provider", "fixture"}, {"registry", registry},
                       {"scope", scope}, {"completeForInput", complete}};
    return {std::move(result), std::move(scope), std::move(time), complete};
}
} // namespace

int main() {
    std::vector<CatalogHistoryObservation> input;
    input.push_back(observation("registry-a", "2026-01-01", true, "a", {
        record("fixture/a/alpha", "fixture", "a", "alpha", "1.0", "r1"),
        record("fixture/a/beta", "fixture", "a", "beta", "2.0", "r1")}));
    // A partial snapshot records a gap for alpha; it cannot withdraw beta.
    input.push_back(observation("registry-a", "2026-01-02", false, "a", {
        record("fixture/a/alpha", "fixture", "a", "alpha", "1.1", "r2")}));
    // A separate registry scope cannot withdraw records from registry-a.
    input.push_back(observation("registry-b", "2026-01-03", true, "b", {
        record("fixture/b/gamma", "fixture", "b", "gamma", "3.0", "r1")}));
    // Returning to a complete comparable scope withdraws absent beta.
    input.push_back(observation("registry-a", "2026-01-04", true, "a", {
        record("fixture/a/alpha", "fixture", "a", "alpha", "1.1", "r2")}));
    // A later appearance restores beta and retains its original identity history.
    input.push_back(observation("registry-a", "2026-01-05", true, "a", {
        record("fixture/a/alpha", "fixture", "a", "alpha", "1.1", "r2"),
        record("fixture/a/beta", "fixture", "a", "beta", "2.1", "r2")}));

    const Json history = catalog_history(input);
    assert(history.at("format") == "cx-catalog-history/1");
    assert(history.at("scopes").size() == input.size());
    assert(history.at("records").size() == 3);
    const Json* beta = nullptr;
    for (const auto& item : history.at("records"))
        if (item.at("id") == "fixture/a/beta") beta = &item;
    assert(beta != nullptr);
    assert(beta->at("firstObserved").at("observedAt") == "2026-01-01");
    assert(beta->at("status") == "present");
    assert(beta->at("withdrawals").size() == 1);
    assert(beta->at("restorations").size() == 1);
    assert(beta->at("gaps").size() == 2);
    assert(beta->at("record").at("identity").at("revision") == "r2");
}
