// SPDX-License-Identifier: Apache-2.0
#include "editor_advanced_test.hpp"
#include "../src/editor_tsp_snapshot_invalidation.hpp"
using namespace cx;
using namespace cx::editor;
using namespace cx::editor::test;
namespace {
Json ref(int id, int target) { return {{"id", id}, {"kind", 9}, {"flags", 0}, {"typeReferenceId", target}}; }
Json document(const string& uri, const string& text, int version) {
    const auto begin = text.find("tree");
    const auto where = range(text, begin, begin + 4);
    const Json tree{{"id", 1}, {"kind", 3}, {"flags", 0}, {"declaration", {{"node", {{"uri", uri}, {"range", where}}}}},
        {"typeArgs", Json::array({ref(4, 1)})}};
    const Json choice{{"id", 2}, {"kind", 4}, {"flags", 0}, {"subTypes", Json::array({ref(5, 1), ref(6, 1),
        {{"id", 3}, {"kind", 0}, {"flags", 0}, {"name", "unknown"}}})}};
    return {{"version", version}, {"sourceText", text}, {"typeRecords", Json::array({tree, choice})},
        {"observations", Json::array({{{"range", where}, {"computed", 2}, {"declared", 1}, {"expected", 3}}})}};
}
void open_python(Client& client, const string& uri, const string& text, int version) {
    client.send("textDocument/didOpen", {{"textDocument", {{"uri", uri}, {"text", text}, {"version", version}, {"languageId", "python"}}}});
}
Json query(const Client& client, const string& uri, const string& text) {
    const auto begin = text.find("tree");
    return {{"snapshot", client.session.snapshot}, {"arg", {{"uri", uri}, {"range", range(text, begin, begin + 4)}}}};
}
Json import_report(Client& client, Json documents) {
    return client.request("cx/updatePythonTypeRecords", {{"snapshot", client.session.snapshot}, {"documents", client.bindings()},
        {"report", {{"format", "cx-python-type-records/1"}, {"provider", "explicit-local-fixture"},
            {"snapshot", client.session.snapshot}, {"documents", std::move(documents)}}}});
}
}
int main() { return run([] {
    Client client;
    const auto a = client.uri("tree.py"), b = client.uri("other.py");
    const string text = "label = '😀'; tree = None\n";
    open_python(client, a, text, 7); open_python(client, b, text, 8);
    const auto previous = client.session.snapshot;
    require(import_report(client, {{a, document(a, text, 7)}, {b, document(b, text, 8)}})["accepted"] == true, "ordinary CXLSP accepts an explicitly bound Python report");
    require(client.session.snapshot == previous + 1, "one accepted report advances the existing session snapshot");
    auto computed = client.request("typeServer/getComputedType", query(client, a, text));
    require(computed["kind"] == 4 && !computed.contains("pythonTypeRecords"), "wire result is an ordinary TSP Type graph");
    const auto& tree = computed["subTypes"][0];
    require(tree["kind"] == 3 && tree["declaration"]["node"]["uri"] == a, "first reference expands its actual owning definition");
    require(tree["typeArgs"][0]["kind"] == 9 && tree["typeArgs"][0]["typeReferenceId"] == tree["id"], "recursive references target an included concrete type");
    require(computed["subTypes"][1]["kind"] == 9 && computed["subTypes"][1]["typeReferenceId"] == tree["id"], "subsequent references stay inside this returned graph");
    const auto other = client.request("typeServer/getComputedType", query(client, b, text));
    require(other["id"] != computed["id"] && other["subTypes"][0]["id"] != tree["id"], "provider IDs reused by another document remain separately owned");
    require(client.request("typeServer/getDeclaredType", query(client, a, text))["kind"] == 3, "declared type uses the same actual record table");
    require(client.request("typeServer/getExpectedType", query(client, a, text))["name"] == "unknown", "a nested concrete record is addressable without a fabricated type");
    computed["subTypes"][0]["declaration"] = "changed by client";
    require(client.request("typeServer/getComputedType", query(client, a, text))["subTypes"][0]["declaration"].is_object(), "responses own their graphs independently");
    const auto begin = text.find("tree");
    const Json params{{"textDocument", {{"uri", a}, {"version", 7}}}, {"snapshot", client.session.snapshot}, {"range", range(text, begin, begin + 4)}};
    const auto snapshot = client.request("cx/typeSnapshot", params);
    require(snapshot["computedType"]["kind"] == 4 && snapshot["declaredType"]["kind"] == 3, "existing snapshot query materializes real Python graphs");
    SnapshotHandleStore handles(client.session);
    const auto handle = handles.acquire(params);
    auto held = handles.get(handle); held["computedType"] = nullptr;
    require(handles.get(handle)["computedType"]["kind"] == 4, "existing type handles retain owning graph copies");
    auto bad = document(a, text + "changed", 7);
    const auto before_failure = client.session.snapshot;
    auto failure = client.error("cx/updatePythonTypeRecords", {{"snapshot", before_failure}, {"documents", client.bindings()},
        {"report", {{"format", "cx-python-type-records/1"}, {"provider", "explicit-local-fixture"}, {"documents", {{a, bad}}}}}});
    require(failure["code"] == -32802 && client.session.snapshot == before_failure, "same-version different-buffer report is rejected without replacing the snapshot");
    const auto current_text = client.session.documents[a]["text"];
    client.session.documents[a]["text"] = "different same-version buffer";
    require(client.error("typeServer/getComputedType", query(client, a, text))["code"] == -32802, "query requires exact buffer binding even before an edited flag");
    client.session.documents[a]["text"] = current_text;
    bad = document(a, text, 7);
    bad["observations"][0]["computed"] = 999;
    import_report(client, {{a, bad}});
    require(client.error("typeServer/getComputedType", query(client, a, text))["code"] == -32602, "missing record is an explicit provider error");
    bad["typeRecords"] = Json::array({ref(10, 11), ref(11, 10)});
    bad["observations"][0]["computed"] = 10;
    bad["observations"][0]["declared"] = nullptr; bad["observations"][0]["expected"] = nullptr;
    import_report(client, {{a, bad}});
    require(client.error("typeServer/getComputedType", query(client, a, text))["code"] == -32602, "reference-only cycles cannot manufacture a concrete definition");
    bad = document(a, text, 7);
    bad["observations"][0]["computed"] = nullptr;
    bad["observations"][0]["expected"] = nullptr;
    import_report(client, {{a, bad}});
    require(client.request("typeServer/getComputedType", query(client, a, text)).is_null() &&
        client.request("typeServer/getExpectedType", query(client, a, text)).is_null(), "missing provider facts remain unavailable instead of borrowing the declared type");
    bad["typeRecords"].push_back(bad["typeRecords"][0]);
    failure = client.error("cx/updatePythonTypeRecords", {{"snapshot", client.session.snapshot}, {"documents", client.bindings()},
        {"report", {{"format", "cx-python-type-records/1"}, {"provider", "explicit-local-fixture"}, {"documents", {{a, bad}}}}}});
    require(failure["code"] == -32602, "duplicate top-level record identities are rejected explicitly");
    const auto old_query = query(client, a, text);
    client.change(a, text + "\n", 9);
    require(client.error("typeServer/getComputedType", old_query)["code"] == -32802, "editing invalidates the old snapshot rather than reusing provider IDs");
}); }
