// SPDX-License-Identifier: Apache-2.0
#include "catalog_timeline.hpp"
#include <algorithm>
#include <map>
#include <set>
#include <stdexcept>
#include <tuple>
#include <vector>

namespace cx::upstream_native {
namespace {

string field(const Json& object, const char* key) {
    if (!object.is_object()) return {};
    const auto it = object.find(key);
    return it != object.end() && it->is_string() ? it->get<string>() : string{};
}

Json value_or_null(const Json& object, const char* key) {
    if (!object.is_object()) return nullptr;
    const auto it = object.find(key);
    return it == object.end() ? Json(nullptr) : *it;
}

bool matches(const Json& record, const Json& provenance,
             const CatalogTimelineQuery& query) {
    const Json identity = value_or_null(record, "identity");
    string provider = field(identity, "provider");
    string registry = field(identity, "registry");
    if (provider.empty()) provider = field(provenance, "provider");
    if (registry.empty()) registry = field(provenance, "registry");
    string name = field(identity, "name");
    if (name.empty()) name = field(identity, "package");
    if (name.empty()) name = field(record, "name");
    return provider == query.provider && registry == query.registry && name == query.package;
}

std::size_t index_of(const Json& provenance) {
    if (!provenance.is_object() || !provenance.contains("index") ||
        !provenance.at("index").is_number_unsigned()) {
        // JSON assembled by callers may use a signed integer for the index.
        if (!provenance.is_object() || !provenance.contains("index") ||
            !provenance.at("index").is_number_integer() ||
            provenance.at("index").get<long long>() < 0)
            throw std::invalid_argument("history provenance requires a nonnegative index");
    }
    return provenance.at("index").get<std::size_t>();
}

void check_query(const CatalogTimelineQuery& query) {
    if (query.provider.empty() || query.registry.empty() || query.package.empty())
        throw std::invalid_argument("provider, registry and package are required");
}

struct Event {
    std::size_t index;
    string id;
    string kind;
    Json provenance;
    Json version;
    Json revision;
};

int rank_kind(const string& kind) {
    if (kind == "added") return 0;
    if (kind == "withdrawn") return 1;
    if (kind == "reappeared") return 2;
    return 3;
}

Json provenance_for(const CatalogHistoryObservation& observation, std::size_t index) {
    const auto& coverage = observation.result.coverage;
    return Json{{"index", index}, {"scope", observation.scope},
                {"observedAt", observation.observed_at}, {"complete", observation.complete},
                {"provider", field(coverage, "provider")},
                {"registry", field(coverage, "registry")}, {"coverage", coverage}};
}

Json make_report(const CatalogTimelineQuery& query, std::vector<Event> events,
                 std::vector<Json> scopes, bool latest_attributes) {
    std::sort(events.begin(), events.end(), [](const Event& a, const Event& b) {
        return std::make_tuple(a.index, a.id, rank_kind(a.kind)) <
               std::make_tuple(b.index, b.id, rank_kind(b.kind));
    });
    std::sort(scopes.begin(), scopes.end(), [](const Json& a, const Json& b) {
        return index_of(a) < index_of(b);
    });
    Json output_events = Json::array();
    const auto event_count = events.size();
    for (std::size_t i = 0; i < std::min(query.limit, event_count); ++i) {
        const auto& e = events[i];
        output_events.push_back({{"id", e.id}, {"kind", e.kind},
            {"observation", e.provenance}, {"version", e.version}, {"revision", e.revision}});
    }
    Json output_scopes = Json::array();
    for (std::size_t i = 0; i < std::min(query.limit, scopes.size()); ++i)
        output_scopes.push_back(scopes[i]);
    return Json{{"format", "cx-catalog-timeline/1"},
        {"provider", query.provider}, {"registry", query.registry}, {"package", query.package},
        {"attributes", latest_attributes ? "latest-record" : "observed-record"},
        {"events", std::move(output_events)}, {"scopes", std::move(output_scopes)},
        {"eventCount", event_count}, {"scopeCount", scopes.size()},
        {"eventsTruncated", event_count > query.limit},
        {"scopesTruncated", scopes.size() > query.limit}};
}

void append_event(std::vector<Event>& events, const string& id, const string& kind,
                  const Json& provenance, const Json& record) {
    Json version = value_or_null(record, "version");
    Json revision = value_or_null(record, "revision");
    const Json identity = value_or_null(record, "identity");
    if (version.is_null()) version = value_or_null(identity, "version");
    if (revision.is_null()) revision = value_or_null(identity, "revision");
    events.push_back({index_of(provenance), id, kind, provenance, version, revision});
}

} // namespace

Json catalog_timeline(const Json& history, const CatalogTimelineQuery& query) {
    check_query(query);
    if (field(history, "format") != "cx-catalog-history/1" ||
        !history.contains("records") || !history.at("records").is_array() ||
        !history.contains("scopes") || !history.at("scopes").is_array())
        throw std::invalid_argument("expected cx-catalog-history/1");

    std::vector<Event> events;
    std::vector<Json> scopes;
    for (const auto& scope : history.at("scopes")) {
        if (field(scope, "provider") == query.provider &&
            field(scope, "registry") == query.registry) {
            (void)index_of(scope);
            scopes.push_back(scope);
        }
    }
    for (const auto& entry : history.at("records")) {
        const string id = field(entry, "id");
        const Json record = value_or_null(entry, "record");
        const Json identity = value_or_null(entry, "identity");
        Json match_record = record;
        if (!match_record.is_object()) match_record = Json::object();
        if (!identity.is_null()) match_record["identity"] = identity;
        if (id.empty()) continue;
        const auto add = [&](const Json& provenance, const string& kind) {
            if (matches(match_record, provenance, query))
                append_event(events, id, kind, provenance, match_record);
        };
        const Json first = value_or_null(entry, "firstObserved");
        if (!first.is_null()) add(first, "added");
        const Json withdrawals = value_or_null(entry, "withdrawals");
        if (withdrawals.is_array())
            for (const auto& p : withdrawals) add(p, "withdrawn");
        const Json restorations = value_or_null(entry, "restorations");
        if (restorations.is_array())
            for (const auto& p : restorations) add(p, "reappeared");
    }
    return make_report(query, std::move(events), std::move(scopes), true);
}

Json catalog_timeline(const std::vector<CatalogHistoryObservation>& observations,
                      const CatalogTimelineQuery& query) {
    check_query(query);
    struct State {
        Json record;
        string scope;
        bool complete = false;
        bool withdrawn = false;
    };
    std::map<string, State> states;
    std::vector<Event> events;
    std::vector<Json> scopes;
    for (std::size_t index = 0; index < observations.size(); ++index) {
        const auto& observation = observations[index];
        const Json provenance = provenance_for(observation, index);
        const bool selected_scope = field(provenance, "provider") == query.provider &&
                                    field(provenance, "registry") == query.registry;
        if (selected_scope) {
            Json scope = provenance;
            scope["issues"] = observation.result.issues;
            scopes.push_back(std::move(scope));
        }
        std::set<string> seen;
        if (observation.result.records.is_array()) {
            for (const auto& record : observation.result.records) {
                const string id = field(record, "id");
                if (id.empty() || !matches(record, provenance, query) || !seen.insert(id).second)
                    continue;
                auto it = states.find(id);
                if (it == states.end()) {
                    append_event(events, id, "added", provenance, record);
                    it = states.emplace(id, State{}).first;
                } else if (it->second.withdrawn) {
                    append_event(events, id, "reappeared", provenance, record);
                }
                auto& state = it->second;
                state.record = record;
                state.scope = observation.scope;
                state.complete = observation.complete;
                state.withdrawn = false;
            }
        }
        // Only a complete observation of the same nonempty logical boundary
        // can establish withdrawal. Other absences leave the baseline intact.
        if (!selected_scope || !observation.complete || observation.scope.empty() ||
            !observation.result.records.is_array()) continue;
        for (auto& pair : states) {
            auto& state = pair.second;
            if (state.withdrawn || seen.count(pair.first) || !state.complete ||
                state.scope != observation.scope) continue;
            append_event(events, pair.first, "withdrawn", provenance, state.record);
            state.withdrawn = true;
        }
    }
    return make_report(query, std::move(events), std::move(scopes), false);
}

} // namespace cx::upstream_native
