// SPDX-License-Identifier: Apache-2.0
#include "catalog_snapshot_delta_state.hpp"
#include <map>
#include <set>
namespace cx::upstream_native {
namespace {
using Records = std::map<string, Json>;
Records indexed(const Json& rows, const SnapshotDeltaOptions& selection) {
    if (!rows.is_array() || rows.size() > selection.max_records) fail("catalog_snapshot_state", "snapshot record budget exceeded or records are not an array");
    Records result;
    for (const auto& row : rows) {
        if (!row.is_object() || !row.contains("id") || !row.at("id").is_string() || row.at("id").get_ref<const string&>().empty() ||
            !row.contains("identity") || !row.at("identity").is_object()) fail("catalog_snapshot_state", "snapshot records need exact native IDs and identities");
        if (row.at("identity").value("provider", string{}) != selection.provider || row.at("identity").value("registry", string{}) != selection.registry)
            fail("catalog_snapshot_scope", "record provider/registry differs from the explicit snapshot boundary");
        if (!result.emplace(row.at("id").get<string>(), row).second) fail("catalog_snapshot_state", "duplicate native record identity in a snapshot");
    }
    return result;
}
Json rows(const Records& values) { Json result = Json::array(); for (const auto& [id, row] : values) result.push_back(row); return result; }
}
SnapshotDeltaTransition snapshot_delta_transition(const Json& previous, const CollectionResult& input, const SnapshotDeltaOptions& selected) {
    if (selected.provider.empty() || selected.registry.empty() || selected.scope.empty() || selected.snapshot.empty())
        fail("catalog_snapshot_scope", "snapshot-delta requires provider, registry, scope and a source snapshot identity");
    if (!input.coverage.is_object()) fail("catalog_snapshot_state", "snapshot coverage must be an object");
    for (const auto* field : {"provider", "registry", "scope"}) {
        const auto expected = string(field) == "provider" ? selected.provider : string(field) == "registry" ? selected.registry : selected.scope;
        if (input.coverage.contains(field) && (!input.coverage.at(field).is_string() || input.coverage.at(field) != expected))
            fail("catalog_snapshot_scope", string("coverage.") + field + " differs from the explicit snapshot boundary");
    }
    if (input.coverage.contains("complete") && !input.coverage.at("complete").is_boolean()) fail("catalog_snapshot_state", "coverage.complete must be boolean");
    Json state = previous;
    if (state.is_null() || (state.is_object() && state.empty())) state = {{"format", "cx-catalog-snapshot-delta-state/1"}, {"scopes", Json::object()}};
    if (!state.is_object() || state.value("format", string{}) != "cx-catalog-snapshot-delta-state/1" || !state.contains("scopes") || !state.at("scopes").is_object())
        fail("catalog_snapshot_state", "expected cx-catalog-snapshot-delta-state/1");
    const auto key = Json::array({selected.provider, selected.registry, selected.scope}).dump();
    if (!state.at("scopes").contains(key) && state.at("scopes").size() >= 256) fail("catalog_snapshot_state", "snapshot scope count limit exceeded");
    Json entry = state.at("scopes").value(key, Json::object());
    if (!entry.is_object()) fail("catalog_snapshot_state", "stored scope must be an object");
    for (const auto* field : {"provider", "registry", "scope"}) {
        const auto expected = string(field) == "provider" ? selected.provider : string(field) == "registry" ? selected.registry : selected.scope;
        if (entry.contains(field) && entry.at(field) != expected) fail("catalog_snapshot_scope", "stored snapshot scope identity is inconsistent");
        entry[field] = expected;
    }
    auto known = indexed(entry.value("knownRecords", Json::array()), selected);
    auto coverage = input.coverage;
    coverage["provider"] = selected.provider; coverage["registry"] = selected.registry; coverage["scope"] = selected.scope; coverage["snapshot"] = selected.snapshot;
    const bool failed = selected.failed || input.coverage.value("status", string{}) == "failed";
    const bool complete = !failed && coverage.value("complete", false);
    coverage["complete"] = complete;
    CollectionResult current{failed ? Json::array() : input.records, coverage, input.issues};
    const auto observed = indexed(current.records, selected);
    CollectionResult retained{rows(known), {{"provider", selected.provider}, {"registry", selected.registry}, {"scope", selected.scope}, {"complete", false}}, Json::array()};
    auto delta = failed ? collection_delta(CollectionResult{}, current) : collection_delta(retained, current);
    delta["format"] = "cx-catalog-snapshot-delta/1"; delta["consumptionAllowed"] = false;
    delta["ok"] = !failed;
    delta["observation"] = {{"provider", selected.provider}, {"registry", selected.registry}, {"scope", selected.scope},
        {"snapshot", selected.snapshot}, {"status", failed ? "failed" : complete ? "complete" : "partial"}};
    delta["retainedUnobservedIds"] = Json::array();
    delta["missingWithoutWithdrawalEvidence"] = Json::array();
    if (failed) {
        entry["lastObservation"] = {{"snapshot", selected.snapshot}, {"status", "failed"}, {"coverage", coverage}, {"issues", input.issues},
            {"reason", selected.failure.empty() ? string("explicit local observation failed") : selected.failure}};
        delta["accepted"] = false;
    } else {
        if (complete && entry.contains("completeRecords")) {
            auto prior = indexed(entry.at("completeRecords"), selected);
            if (entry.value("completeSnapshot", string{}) == selected.snapshot && prior != observed)
                fail("catalog_snapshot_identity", "the same complete snapshot identity names different record declarations");
            CollectionResult previous_complete{rows(prior), entry.at("completeCoverage"), Json::array()};
            const auto withdrawal = collection_delta(previous_complete, current);
            for (const auto& id : withdrawal.at("withdrawn"))
                if (known.contains(id.get<string>())) delta["withdrawn"].push_back(id);
            delta["withdrawalEvidence"] = {{"previousCompleteSnapshot", entry.at("completeSnapshot")}, {"currentCompleteSnapshot", selected.snapshot}};
        }
        std::set<string> removed;
        for (const auto& item : delta.at("removed")) removed.insert(item.get<string>());
        for (const auto& id : removed) known.erase(id);
        for (const auto& [id, row] : known) if (!observed.contains(id)) {
            if (!complete) delta["retainedUnobservedIds"].push_back(id);
            else {
                bool withdrawn = false; for (const auto& item : delta.at("withdrawn")) if (item == id) withdrawn = true;
                if (!withdrawn) delta["missingWithoutWithdrawalEvidence"].push_back(id);
            }
        }
        if (complete) known = observed;
        else for (const auto& [id, row] : observed) known[id] = row;
        if (known.size() > selected.max_records) fail("catalog_snapshot_state", "retained observed record budget exceeded");
        entry["knownRecords"] = rows(known); entry["lastAcceptedSnapshot"] = selected.snapshot;
        entry["lastObservation"] = {{"snapshot", selected.snapshot}, {"status", complete ? "complete" : "partial"}, {"coverage", coverage}, {"issues", input.issues}};
        if (complete) { entry["completeRecords"] = current.records; entry["completeCoverage"] = coverage; entry["completeSnapshot"] = selected.snapshot; }
        delta["accepted"] = true;
    }
    delta["knownRecords"] = known.size();
    state["scopes"][key] = std::move(entry);
    return {std::move(state), std::move(delta)};
}
}
