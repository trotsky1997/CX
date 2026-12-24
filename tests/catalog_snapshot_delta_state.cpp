// SPDX-License-Identifier: Apache-2.0
#include "../src/catalog_snapshot_delta_state.hpp"
#include "../src/catalog_flow_dispatch.hpp"
#include <cassert>
using namespace cx;
using namespace cx::upstream_native;
namespace {
Json record(const char* id, int value, const char* provider = "p", const char* registry = "r") {
    return {{"format", "cx-upstream-record/1"}, {"id", id}, {"recordSha256", "opaque-fixture-value"},
        {"identity", {{"provider", provider}, {"registry", registry}, {"name", "same-name"}, {"version", "1"}}},
        {"capability", "metadata-only"}, {"package", {{"format", "cx-package/1"}, {"value", value}}}};
}
CollectionResult observation(Json records, bool complete) { return {std::move(records), {{"provider", "p"}, {"registry", "r"}, {"scope", "entire-registry"}, {"complete", complete}}, Json::array()}; }
}
void test_explicit_removal() {
    SnapshotDeltaOptions options;
    options.provider = "conda";
    options.registry = "local";
    options.scope = "repodata";
    options.snapshot = "a";
    auto linux = record("linux", 1, "conda", "local");
    auto windows = record("windows", 1, "conda", "local");
    linux["identity"]["revision"] = {{"subdir", "linux-64"}, {"filename", "demo.conda"}};
    windows["identity"]["revision"] = {{"subdir", "win-64"}, {"filename", "demo.conda"}};
    CollectionResult input{Json::array({linux, windows}), {{"complete", true}}, Json::array()};
    const auto first = snapshot_delta_transition({}, input, options);
    options.snapshot = "b";
    input.records = Json::array();
    input.coverage["complete"] = false;
    input.coverage["removed"] = Json::array({{{"subdir", "linux-64"}, {"filename", "demo.conda"}}});
    const auto partial = snapshot_delta_transition(first.state, input, options);
    assert(partial.delta.at("removed") == Json::array({"linux"}));
    assert(partial.delta.at("retainedUnobservedIds") == Json::array({"windows"}));
    assert(partial.delta.at("knownRecords") == 1);
    options.snapshot = "c";
    input.coverage.erase("removed");
    input.coverage["complete"] = true;
    input.records = Json::array({windows});
    const auto complete = snapshot_delta_transition(partial.state, input, options);
    assert(complete.delta.at("withdrawn").empty());
    assert(complete.delta.at("removed").empty());
    assert(complete.delta.at("knownRecords") == 1);
}

int main() {
    test_explicit_removal();
    SnapshotDeltaOptions select; select.provider = "p"; select.registry = "r"; select.scope = "entire-registry"; select.snapshot = "one";
    const auto first = snapshot_delta_transition(Json::object(), observation(Json::array({record("one", 1), record("two", 1)}), true), select);
    assert(first.delta.at("added").size() == 2 && first.delta.at("withdrawn").empty());
    select.snapshot = "partial";
    const auto partial = snapshot_delta_transition(first.state, observation(Json::array({record("one", 2)}), false), select);
    assert(partial.delta.at("changed").size() == 1 && partial.delta.at("withdrawn").empty());
    assert(partial.delta.at("retainedUnobservedIds") == Json::array({"two"}) && partial.delta.at("knownRecords") == 2);
    select.snapshot = "failed"; select.failed = true; select.failure = "explicit unavailable local observation";
    const auto failed = snapshot_delta_transition(partial.state, observation(Json::array(), false), select);
    assert(failed.delta.at("ok") == false && failed.delta.at("accepted") == false && failed.delta.at("knownRecords") == 2);
    assert(failed.delta.at("added").empty() && failed.delta.at("changed").empty() && failed.delta.at("withdrawn").empty());
    select.snapshot = "complete-two"; select.failed = false;
    const auto complete = snapshot_delta_transition(failed.state, observation(Json::array({record("one", 2)}), true), select);
    assert(complete.delta.at("changed").empty() && complete.delta.at("withdrawn") == Json::array({"two"}));
    assert(complete.delta.at("withdrawalEvidence").at("previousCompleteSnapshot") == "one");
    auto other = select; other.provider = "q"; other.registry = "R"; other.snapshot = "q-one";
    CollectionResult other_input{Json::array({record("one", 9, "q", "R")}), {{"complete", true}}, Json::array()};
    const auto separate = snapshot_delta_transition(complete.state, other_input, other);
    assert(separate.delta.at("added").size() == 1 && separate.state.at("scopes").size() == 2);
    bool rejected = false;
    try { snapshot_delta_transition(complete.state, observation(Json::array({record("one", 99)}), true), select); }
    catch (const internal::Failure&) { rejected = true; }
    assert(rejected); // one immutable identity cannot name conflicting complete declarations

    Temp arena;
    const auto input = arena.dir / "view.json", state = arena.dir / "state.json", output = arena.dir / "delta-one.json";
    auto view = [&](Json records, bool full, const char* snapshot) { return Json{{"format", "cx-catalog-view/1"}, {"manifest", {{"snapshotId", snapshot}}},
        {"coverage", {{"provider", "p"}, {"registry", "r"}, {"scope", "entire-registry"}, {"complete", full}}}, {"records", records}}; };
    write(input, view(Json::array({record("one", 1), record("two", 1)}), true, "first").dump());
    Json request{{"catalogs", Json::array({u8(input)})}, {"provider", "p"}, {"registry", "r"}, {"scope", "entire-registry"},
        {"state", u8(state)}, {"destination", u8(output)}};
    const auto committed = dispatch_catalog_flow("snapshot-delta", request);
    assert(committed.at("snapshotState").at("updated") == true && Json::parse(read(output)).at("added").size() == 2);
    assert(Json::parse(read(state)).at("format") == "cx-catalog-snapshot-delta-state/1");
    write(input, view(Json::array({record("one", 2)}), false, "partial").dump());
    request["destination"] = u8(arena.dir / "delta-partial.json");
    assert(dispatch_catalog_flow("snapshot-delta", request).at("withdrawn").empty());
    write(input, view(Json::array({record("one", 2)}), true, "final").dump());
    request["destination"] = u8(arena.dir / "delta-final.json");
    assert(dispatch_catalog_flow("snapshot-delta", request).at("withdrawn") == Json::array({"two"}));
}
