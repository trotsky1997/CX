// SPDX-License-Identifier: Apache-2.0
#include "../src/editor_tsp_snapshot_invalidation.hpp"
#include <cassert>
#include <chrono>
#include <stdexcept>

using namespace cx;
using namespace cx::editor;

namespace {

Json query(const string& uri) {
    return Json{{"textDocument", {{"uri", uri}}},
                {"range", {{"start", {{"line", 0}, {"character", 0}}},
                           {"end", {{"line", 0}, {"character", 1}}}}}};
}

Json doc(const string& text, int version) {
    return Json{{"text", text}, {"version", version}};
}

Json fact_doc(const string& text, int version) {
    return Json{{"version", version}, {"sourceText", text},
                {"nodes", Json::array()}, {"types", Json::array()},
                {"declarations", Json::array()}};
}

void expect_stale(SnapshotHandleStore& store, SnapshotHandleStore::Handle handle) {
    bool caught = false;
    try { (void)store.get(handle); }
    catch (const RpcFault& fault) {
        caught = true;
        assert(fault.code == -32001);
        assert(fault.data.at("handle") == handle);
    }
    assert(caught);
    assert(!store.release(handle));
}

void test_invalidation() {
    const string a = "file:///a.cx";
    const string b = "file:///b.cx";
    Session session;
    session.snapshot = 7;
    session.documents[a] = doc("a", 1);
    session.documents[b] = doc("b", 1);
    SnapshotHandleStore store(session);
    const auto ha = store.acquire(query(a));
    const auto hb = store.acquire(query(b));
    Json owned = store.get(ha);
    assert(owned.at("snapshot") == 7);
    owned["status"] = "modified";
    assert(store.get(ha).at("status") != "modified");

    // Source changes invalidate even when the version and snapshot are unchanged.
    session.documents[b]["text"] = "c";
    store.synchronize();
    expect_stale(store, hb);
    assert(store.get(ha).at("uri") == a);
    const auto hb2 = store.acquire(query(b));
    session.documents[b]["version"] = 3;
    expect_stale(store, hb2);
    assert(store.get(ha).at("uri") == a);

    session.documents.erase(a);
    expect_stale(store, ha);
    session.documents[a] = doc("a", 1);
    expect_stale(store, ha);
    const auto reopened = store.acquire(query(a));
    assert(reopened != ha);
    assert(store.get(reopened).at("uri") == a);

    session.project_context["revision"] = 1;
    expect_stale(store, reopened);
    const auto hd = store.acquire(query(a));
    session.configuration["mode"] = "changed";
    expect_stale(store, hd);
    const auto he = store.acquire(query(a));
    ++session.snapshot;
    expect_stale(store, he);
}

void test_facts() {
    const string a = "file:///a.cx";
    const string b = "file:///b.cx";
    Session session;
    session.snapshot = 4;
    session.documents[a] = doc("ab", 1);
    session.documents[b] = doc("b", 1);
    session.facts = Json{{"format", "cx-editor-facts/1"},
                         {"snapshot", 4}, {"documents", Json::object()}};
    session.facts["documents"][a] = fact_doc("ab", 1);
    session.facts["documents"][b] = fact_doc("b", 1);
    SnapshotHandleStore store(session);
    const auto ha = store.acquire(query(a));
    const auto hb = store.acquire(query(b));
    session.facts["documents"][b]["nodes"].push_back(Json{{"range", query(b).at("range")},
                                                         {"computedType", "T"}});
    expect_stale(store, hb);
    assert(store.get(ha).at("uri") == a);
    auto& nodes = session.facts["documents"][a]["nodes"];
    nodes.push_back(Json{{"range", query(a).at("range")}, {"computedType", "U"}});
    expect_stale(store, ha);
    const auto computed = store.acquire(query(a));
    assert(store.get(computed).at("computedType") == "U");

    // A different range does not affect the selected result.
    Json other_range = query(a).at("range");
    other_range["start"]["character"] = 1;
    other_range["end"]["character"] = 2;
    nodes.push_back(Json{{"range", other_range}, {"computedType", "Other"}});
    assert(store.get(computed).at("computedType") == "U");
    auto other_query = query(a);
    other_query["range"] = other_range;
    const auto other = store.acquire(other_query);
    nodes[0]["computedType"] = "V";
    expect_stale(store, computed);
    assert(store.get(other).at("computedType") == "Other");

    const auto expected = store.acquire(query(a));
    nodes[0]["expectedType"] = "Expected";
    expect_stale(store, expected);
    const auto declared = store.acquire(query(a));
    assert(store.get(declared).at("expectedType") == "Expected");
    nodes[0]["declaredType"] = "Declared";
    expect_stale(store, declared);

    const auto declaration = store.acquire(query(a));
    Json declaration_fact{{"range", query(a).at("range")}, {"name", "first"}};
    session.facts["documents"][a]["declarations"].push_back(declaration_fact);
    expect_stale(store, declaration);
    const auto changed_declaration = store.acquire(query(a));
    Json owned = store.get(changed_declaration);
    assert(owned.at("declarations").at(0).at("name") == "first");
    session.facts["documents"][a]["declarations"][0]["name"] = "second";
    expect_stale(store, changed_declaration);
    assert(owned.at("declarations").at(0).at("name") == "first");
    assert(store.get(other).at("computedType") == "Other");
}

void test_source_and_fact_binding() {
    const string uri = "file:///a.cx";
    Session session;
    session.snapshot = 8;
    session.documents[uri] = doc("ab", 1);
    session.facts = Json{{"format", "cx-editor-facts/1"}, {"snapshot", 8},
                         {"documents", {{uri, fact_doc("ab", 1)}}}};
    SnapshotHandleStore store(session);
    const auto first = store.acquire(query(uri));
    const auto second = store.acquire(query(uri));
    // Even a change outside the queried range invalidates the source binding.
    session.documents[uri]["text"] = "ac";
    session.facts["documents"][uri]["sourceText"] = "ac";
    expect_stale(store, first);
    expect_stale(store, second);
    const auto fresh = store.acquire(query(uri));
    // A mismatched fact source makes the native query stale.
    session.facts["documents"][uri]["sourceText"] = "ab";
    expect_stale(store, fresh);
    bool caught = false;
    try { (void)store.acquire(query(uri)); }
    catch (const RpcFault& fault) { caught = true; assert(fault.code == -32001); }
    assert(caught);
    session.facts["documents"][uri]["sourceText"] = "ac";
    const auto reopened = store.acquire(query(uri));
    assert(reopened > fresh);
}

void test_bounds_and_errors() {
    const string uri = "file:///a.cx";
    Session session;
    session.snapshot = 5;
    session.documents[uri] = doc("a", 1);
    SnapshotHandleStore::Options options;
    options.capacity = 2;
    options.lifetime = std::chrono::minutes(1);
    SnapshotHandleStore store(session, options);
    const auto a = store.acquire(query(uri));
    const auto b = store.acquire(query(uri));
    const auto c = store.acquire(query(uri));
    assert(store.size() == 2);
    expect_stale(store, a);
    assert(store.release(b));
    assert(!store.release(b));
    store.clear();
    expect_stale(store, c);
    const auto d = store.acquire(query(uri));
    assert(d > c);
    Json params = query(uri);
    params["snapshot"] = 4;
    bool caught = false;
    try { (void)store.acquire(params); }
    catch (const RpcFault& fault) { caught = true; assert(fault.code == -32001); }
    assert(caught);
    assert(store.get(d).at("snapshot") == 5);
    params = query(uri);
    params["textDocument"]["version"] = 0;
    caught = false;
    try { (void)store.acquire(params); }
    catch (const RpcFault& fault) { caught = true; assert(fault.code == -32001); }
    assert(caught);
    params = query(uri);
    params["range"]["end"]["character"] = 99;
    caught = false;
    try { (void)store.acquire(params); }
    catch (const RpcFault& fault) { caught = true; assert(fault.code == -32602); }
    assert(caught);
    assert(store.get(d).at("snapshot") == 5);
    options.capacity = 0;
    caught = false;
    try { SnapshotHandleStore invalid(session, options); }
    catch (const std::invalid_argument&) { caught = true; }
    assert(caught);
    options.capacity = 1;
    options.lifetime = std::chrono::milliseconds(0);
    caught = false;
    try { SnapshotHandleStore invalid(session, options); }
    catch (const std::invalid_argument&) { caught = true; }
    assert(caught);
}

void test_native_provider() {
    const string uri = "file:///project/main.cpp";
    Session session;
    session.native_tsp = true;
    session.snapshot = 9;
    session.documents[uri] = doc("a", 1);
    session.documents[uri]["languageId"] = "cpp";
    session.facts = Json{{"format","cx-editor-facts/1"},{"snapshot",9},{"documents",{{uri,fact_doc("a",1)}}}};
    session.facts["documents"][uri]["nodes"].push_back({{"range",query(uri).at("range")},{"computedType","Legacy"}});
    session.provider_facts = Json{{"format","cx-editor-facts/1"},{"snapshot",9},{"documents",{{uri,fact_doc("a",1)}}}};
    auto& nodes=session.provider_facts["documents"][uri]["nodes"];
    nodes.push_back({{"range",query(uri).at("range")},{"computedType","Incompatible"}});
    SnapshotHandleStore store(session);
    const auto missing=store.acquire(query(uri));
    assert(store.get(missing).at("provider")=="cxtsp");
    assert(store.get(missing).at("status")=="typeAbsent");
    assert(store.get(missing).at("computedType").is_null());
    const Json type={{"kind","cx.native-type/1"},{"spelling","int"}};
    nodes[0]["computedType"]=type;
    expect_stale(store,missing);
    const auto available=store.acquire(query(uri));
    assert(store.get(available).at("status")=="ok");
    assert(store.get(available).at("computedType")==type);
    session.facts["documents"][uri]["nodes"][0]["computedType"]="OtherLegacy";
    assert(store.get(available).at("computedType")==type);
    nodes[0]["computedType"]["spelling"]="long";
    expect_stale(store,available);
}

void test_dispatch() {
    const string uri = "file:///a.cx";
    Session session;
    session.snapshot = 3;
    session.documents[uri] = doc("a", 1);
    const Json acquired = snapshot_handle_request(session, "cx/typeSnapshot/acquire", query(uri));
    assert(acquired.at("snapshot") == 3);
    const Json handle{{"handle", acquired.at("handle")}};
    Json result = snapshot_handle_request(session, "cx/typeSnapshot/get", handle);
    assert(result.at("uri") == uri);
    result["uri"] = "modified";
    assert(snapshot_handle_request(session, "cx/typeSnapshot/get", handle).at("uri") == uri);
    assert(snapshot_handle_request(session, "cx/typeSnapshot/release", handle).at("released") == true);
    assert(snapshot_handle_request(session, "cx/typeSnapshot/release", handle).at("released") == false);
    bool caught = false;
    try { (void)snapshot_handle_request(session, "cx/typeSnapshot/get", handle); }
    catch (const RpcFault& fault) { caught = true; assert(fault.code == -32001); }
    assert(caught);
    caught = false;
    try { (void)snapshot_handle_request(session, "cx/typeSnapshot/get", Json{{"handle", -1}}); }
    catch (const RpcFault& fault) { caught = true; assert(fault.code == -32602); }
    assert(caught);
    caught = false;
    try { (void)snapshot_handle_request(session, "cx/typeSnapshot/unknown", handle); }
    catch (const RpcFault& fault) { caught = true; assert(fault.code == -32601); }
    assert(caught);
}

} // namespace

int main() {
    test_invalidation();
    test_facts();
    test_source_and_fact_binding();
    test_bounds_and_errors();
    test_native_provider();
    test_dispatch();
}
