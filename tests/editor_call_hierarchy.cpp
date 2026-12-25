// SPDX-License-Identifier: Apache-2.0
#include "../src/editor_call_hierarchy.hpp"

#include <cassert>

using namespace cx::editor;
using cx::Json;
using cx::string;

namespace {
Json pos(int line, int character) {
    return Json{{"line", line}, {"character", character}};
}
Json range(int line, int start, int end) {
    return Json{{"start", pos(line, start)}, {"end", pos(line, end)}};
}
Json symbol(const string& id, const string& name, int line, int kind = 12) {
    return Json{{"symbolId", id}, {"name", name}, {"kind", kind},
                {"range", range(line, 0, 18)}, {"selectionRange", range(line, 0, 3)}};
}
Json call(const string& caller, const string& callee, int line, int start, int end) {
    return Json{{"callerId", caller}, {"calleeId", callee}, {"range", range(line, start, end)}};
}
void add_document(Session& session, const string& uri, const Json& symbols, const Json& calls) {
    const string text = "foo() bar() baz() \nfoo() bar() baz() \nfoo() bar() baz() \n";
    session.documents[uri] = Json{{"uri", uri}, {"version", 1}, {"text", text}};
    session.provider_facts["documents"][uri] = Json{{"version", 1}, {"sourceText", text},
                                                   {"symbols", symbols}, {"calls", calls}};
}
Json prepare(const Session& session, const string& uri, int line, int character) {
    return native_call_hierarchy(session, "textDocument/prepareCallHierarchy",
        Json{{"textDocument", {{"uri", uri}}}, {"position", pos(line, character)}});
}
Json expand(const Session& session, const string& method, const Json& item) {
    return native_call_hierarchy(session, method, Json{{"item", item}});
}
template<class F> void expect_fault(int code, F fn) {
    bool caught = false;
    try { fn(); } catch (const RpcFault& fault) { caught = true; assert(fault.code == code); }
    assert(caught);
}
} // namespace

int main() {
    const string a = "file:///a.cpp";
    const string b = "file:///b.cpp";
    Session session;
    session.snapshot = 7;
    session.provider_facts["snapshot"] = 7;
    Json nested = symbol("a", "foo", 0);
    nested["children"] = Json::array({symbol("nested", "foo", 1, 6)});
    add_document(session, a, Json::array({nested, symbol("overload", "foo", 2)}),
        Json::array({call("a", "b", 0, 6, 9), call("a", "b", 0, 12, 15),
                     call("a", "b", 0, 6, 9), call("a", "a", 0, 0, 3),
                     call("a", "missing", 0, 3, 4), call("b", "a", 0, 3, 4),
                     call("a", "overload", 2, 6, 9)}));
    // The nested symbol is a separate identity despite the shared name.
    add_document(session, b, Json::array({symbol("b", "foo", 0)}),
        Json::array({call("b", "nested", 0, 6, 9)}));

    const auto prepared = prepare(session, a, 0, 1);
    assert(prepared.is_array() && prepared.size() == 1);
    const auto item = prepared.at(0);
    assert(item.at("range") == range(0, 0, 18));
    assert(item.at("selectionRange") == range(0, 0, 3));
    assert(item.at("data").at("symbolId") == "a");
    session.local_provider = true;
    const auto locally_mapped = prepare(session, a, 0, 1);
    assert(locally_mapped.size() == 1 && locally_mapped[0]["range"] == item["range"]);
    auto detached = locally_mapped[0]["range"];
    detached["start"]["character"] = 99;
    assert(prepare(session, a, 0, 1)[0]["range"] == item["range"]);
    session.local_provider = false;
    const auto outgoing = expand(session, "callHierarchy/outgoingCalls", item);
    assert(outgoing.size() == 2);
    bool saw_b = false, saw_self = false;
    for (const auto& edge : outgoing) {
        const auto id = edge.at("to").at("data").at("symbolId");
        if (id == "b") {
            saw_b = true;
            assert(edge.at("to").at("uri") == b);
            assert(edge.at("fromRanges").size() == 2);
            assert(edge.at("fromRanges").at(0) == range(0, 6, 9));
            assert(edge.at("fromRanges").at(1) == range(0, 12, 15));
        } else if (id == "a") {
            saw_self = true;
            assert(edge.at("fromRanges").at(0) == range(0, 0, 3));
        } else assert(false);
    }
    assert(saw_b && saw_self);
    const auto b_item = prepare(session, b, 0, 1).at(0);
    const auto incoming_b = expand(session, "callHierarchy/incomingCalls", b_item);
    assert(incoming_b.size() == 1);
    assert(incoming_b.at(0).at("from").at("uri") == a);
    assert(incoming_b.at(0).at("fromRanges").size() == 2);
    const auto nested_item = prepare(session, a, 1, 1).at(0);
    const auto incoming_nested = expand(session, "callHierarchy/incomingCalls", nested_item);
    assert(incoming_nested.size() == 1);
    assert(incoming_nested.at(0).at("from").at("uri") == b);
    assert(incoming_nested.at(0).at("fromRanges").at(0) == range(0, 6, 9));
    const auto overload = prepare(session, a, 2, 1).at(0);
    assert(expand(session, "callHierarchy/incomingCalls", overload).empty());
    assert(prepare(session, a, 0, 5).empty());
    assert(native_call_hierarchy(session, "callHierarchy/outgoingCalls", Json{{"item", item}, {"limit", 0}}).empty());
    assert(native_call_hierarchy(session, "callHierarchy/outgoingCalls", Json{{"item", item}, {"limit", 1}}).size() == 1);

    // Changes invalidate saved items and prevent use of stale facts.
    ++session.snapshot;
    assert(expand(session, "callHierarchy/outgoingCalls", item).empty());
    assert(prepare(session, a, 0, 1).empty());
    session.provider_facts["snapshot"] = session.snapshot;
    ++session.documents[b]["version"].get_ref<Json::number_integer_t&>();
    assert(prepare(session, b, 0, 1).empty());
    const auto fresh = prepare(session, a, 0, 1).at(0);
    assert(expand(session, "callHierarchy/outgoingCalls", fresh).size() == 1);
    session.documents[a]["text"] = "changed";
    assert(prepare(session, a, 0, 1).empty());
    session.documents[a]["text"] = session.provider_facts["documents"][a]["sourceText"];

    // Duplicate IDs at different declarations are ambiguous and unusable.
    session.provider_facts["documents"][a]["symbols"].push_back(symbol("a", "foo", 2));
    assert(prepare(session, a, 0, 1).empty());
    expect_fault(-32602, [&] { expand(session, "callHierarchy/incomingCalls", Json::object()); });
    expect_fault(-32602, [&] {
        native_call_hierarchy(session, "textDocument/prepareCallHierarchy",
            Json{{"textDocument", {{"uri", a}}}, {"position", pos(-1, 0)}});
    });
    expect_fault(-32602, [&] {
        native_call_hierarchy(session, "callHierarchy/outgoingCalls", Json{{"item", item}, {"limit", -1}});
    });
    expect_fault(-32601, [&] { native_call_hierarchy(session, "unknown", Json::object()); });
    return 0;
}
