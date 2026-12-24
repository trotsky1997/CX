// SPDX-License-Identifier: Apache-2.0
#include "catalog_history.hpp"
#include <map>
#include <set>
#include <tuple>

namespace cx::upstream_native {
namespace {

string text_field(const Json& value, const char* key) {
    if (!value.is_object()) return {};
    const auto it = value.find(key);
    return it != value.end() && it->is_string() ? it->get<string>() : string{};
}

Json stable_record(const Json& record) {
    Json out = record;
    if (out.is_object()) out.erase("observed");
    return out;
}

struct Entry {
    Json identity;
    Json record;
    Json first;
    Json last;
    Json appearances = Json::array();
    Json gaps = Json::array();
    Json withdrawals = Json::array();
    Json restorations = Json::array();
    bool present = false;
    bool withdrawn = false;
    string last_scope;
    bool last_complete = false;
};

} // namespace

Json catalog_history(const std::vector<CatalogHistoryObservation>& observations) {
    std::map<string, Entry> entries;
    Json scopes = Json::array();
    for (std::size_t index = 0; index < observations.size(); ++index) {
        const auto& observation = observations[index];
        const auto& coverage = observation.result.coverage;
        const string provider = text_field(coverage, "provider");
        const string registry = text_field(coverage, "registry");
        Json scope_info{{"index", index}, {"scope", observation.scope},
                        {"observedAt", observation.observed_at},
                        {"complete", observation.complete},
                        {"provider", provider}, {"registry", registry},
                        {"coverage", coverage}, {"issues", observation.result.issues}};
        scopes.push_back(scope_info);

        std::set<string> seen;
        if (observation.result.records.is_array()) {
            for (const auto& record : observation.result.records) {
                const string id = text_field(record, "id");
                if (id.empty()) continue;
                seen.insert(id);
                auto& entry = entries[id];
                entry.identity = record.value("identity", Json::object());
                entry.record = stable_record(record);
                const Json provenance{{"index", index}, {"scope", observation.scope},
                    {"observedAt", observation.observed_at}, {"provider", provider},
                    {"registry", registry}, {"complete", observation.complete},
                    {"coverage", coverage}};
                if (!entry.present && entry.first.is_null()) entry.first = provenance;
                if (entry.withdrawn) entry.restorations.push_back(provenance);
                entry.last = provenance;
                entry.appearances.push_back(provenance);
                entry.present = true;
                entry.withdrawn = false;
                entry.last_scope = observation.scope;
                entry.last_complete = observation.complete;
            }
        }
        for (auto& pair : entries) {
            auto& entry = pair.second;
            if (!entry.present || seen.count(pair.first)) continue;
            const bool comparable = entry.last_complete && observation.complete &&
                !entry.last_scope.empty() && entry.last_scope == observation.scope;
            if (comparable) {
                const Json provenance{{"index", index}, {"scope", observation.scope},
                    {"observedAt", observation.observed_at}, {"provider", provider},
                    {"registry", registry}, {"complete", observation.complete},
                    {"coverage", coverage}};
                entry.withdrawals.push_back(provenance);
                entry.withdrawn = true;
                entry.present = false;
                entry.last = provenance;
            } else {
                entry.gaps.push_back({{"index", index}, {"scope", observation.scope},
                    {"observedAt", observation.observed_at}, {"provider", provider},
                    {"registry", registry}, {"complete", observation.complete},
                    {"coverage", coverage}});
            }
        }
        // A present record in a partial or different scope starts a new
        // comparison baseline for subsequent observations.
    }

    Json records = Json::array();
    for (const auto& pair : entries) {
        const auto& e = pair.second;
        records.push_back({{"id", pair.first}, {"identity", e.identity},
            {"record", e.record}, {"firstObserved", e.first}, {"lastObserved", e.last},
            {"observations", e.appearances}, {"gaps", e.gaps},
            {"withdrawals", e.withdrawals}, {"restorations", e.restorations},
            {"status", e.withdrawn ? "withdrawn" : "present"}});
    }
    return Json{{"format", "cx-catalog-history/1"}, {"scopes", std::move(scopes)},
                {"records", std::move(records)}};
}

} // namespace cx::upstream_native
