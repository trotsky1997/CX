// SPDX-License-Identifier: Apache-2.0
#include "../src/editor_inlay_hints.hpp"
#include <cassert>

using namespace cx::editor;
using cx::Json;
using cx::string;

namespace {
Json pos(int line, int character) {
    return Json{{"line", line}, {"character", character}};
}
Json span(int line, int start, int end) {
    return Json{{"start", pos(line, start)}, {"end", pos(line, end)}};
}
Json document() {
    return Json{{"text", "auto x = 1;\r\nf(42);\n"}, {"version", 3}};
}
Json facts() {
    return Json{
        {"version", 3},
        {"autoTypes", Json::array({Json{{"range", span(0, 0, 4)}, {"type", "int"}}})},
        {"calls", Json::array({Json{
            {"parameters", Json::array({Json{{"name", "count"}}})},
            {"arguments", Json::array({Json{{"range", span(1, 2, 4)}, {"parameterIndex", 0}}})}
        }})}
    };
}
void test_explicit_facts_and_range() {
    auto hints = prepare_inlay_hints(document(), facts(),
        Json{{"start", pos(0, 0)}, {"end", pos(99, 99)}}, 512);
    assert(hints.size() == 2);
    assert(hints.at(0).at("position") == pos(0, 4));
    assert(hints.at(0).at("label") == ": int");
    assert(hints.at(0).at("kind") == 1);
    assert(hints.at(1).at("position") == pos(1, 2));
    assert(hints.at(1).at("label") == "count:");
    assert(hints.at(1).at("kind") == 2);
    auto selected = prepare_inlay_hints(document(), facts(), span(1, 2, 5), 512);
    assert(selected.size() == 1 && selected.at(0) == hints.at(1));
    assert(prepare_inlay_hints(document(), facts(), span(0, 0, 4), 512).empty());
    assert(prepare_inlay_hints(document(), facts(), span(0, 0, 10), 0).empty());
    assert(prepare_inlay_hints(document(), facts(),
        Json{{"start", pos(0, 0)}, {"end", pos(5, 0)}}, 1).size() == 1);
    assert(adapt_inlay_hints(hints, Json::object()) == hints);
}
void test_missing_and_invalid_facts() {
    Json data = Json::object();
    data["types"] = Json::array({
        Json{{"kind", "explicit"}, {"range", span(0, 0, 4)}, {"type", "int"}},
        Json{{"kind", "auto"}, {"range", span(0, 0, 4)}},
        Json{{"kind", "auto"}, {"range", span(0, 0, 100)}, {"type", "int"}}
    });
    data["calls"] = Json::array({Json{{"arguments", Json::array({
        Json{{"range", span(1, 2, 4)}},
        Json{{"range", span(1, 2, 4)}, {"parameterIndex", 9}}
    })}, {"parameters", Json::array()}}});
    assert(prepare_inlay_hints(document(), data,
        Json{{"start", pos(0, 0)}, {"end", pos(2, 0)}}, 512).empty());
    bool rejected = false;
    try { prepare_inlay_hints(document(), data, span(0, 5, 2), 512); }
    catch (const RpcFault& fault) { rejected = fault.code == -32602; }
    assert(rejected);
}
void test_session_freshness() {
    Session session;
    const string uri = "file:///inlay-test.cpp";
    session.documents[uri] = document();
    session.provider_facts["documents"][uri] = facts();
    Json params{{"textDocument", Json{{"uri", uri}}},
                {"range", Json{{"start", pos(0, 0)}, {"end", pos(2, 0)}}}};
    assert(inlay_hints(session, params).size() == 2);
    session.provider_facts["documents"][uri]["version"] = 2;
    assert(inlay_hints(session, params).empty());
    session.provider_facts["documents"][uri]["version"] = 3;
    session.provider_facts["documents"][uri]["sourceText"] = "different";
    assert(inlay_hints(session, params).empty());
    params["textDocument"]["version"] = 2;
    bool rejected = false;
    try { inlay_hints(session, params); }
    catch (const RpcFault& fault) { rejected = fault.code == -32802; }
    assert(rejected);
}
void test_utf16_clamping() {
    const Json doc{{"text", "\xf0\x9f\x98\x80 auto x\r\n"}};
    const Json data{{"autoTypes", Json::array({
        Json{{"range", span(0, 3, 7)}, {"type", "int"}},
        Json{{"range", span(0, 3, 11)}, {"type", "invalid"}}
    })}};
    auto hints = prepare_inlay_hints(doc, data,
        Json{{"start", pos(0, 0)}, {"end", pos(30, 500)}}, 512);
    assert(hints.size() == 1);
    assert(hints.at(0).at("position") == pos(0, 7));
}
void expect_resolve_fault(Session& session, const Json& hint, int code) {
    bool rejected = false;
    try { resolve_inlay_hint(session, hint); }
    catch (const RpcFault& fault) { rejected = fault.code == code; }
    assert(rejected);
}
void test_resolve() {
    Session session;
    const string uri = "file:///inlay-resolve.cpp";
    session.snapshot = 7;
    session.documents[uri] = document();
    session.provider_facts["documents"][uri] = facts();
    session.provider_facts["documents"][uri]["sourceText"] = document()["text"];
    session.provider_facts["snapshot"] = session.snapshot;
    session.client_capabilities = Json{{"textDocument", Json{{"inlayHint", Json{
        {"resolveSupport", Json{{"properties", Json::array({"tooltip"})}}}
    }}}}};
    const Json params{{"textDocument", Json{{"uri", uri}}},
        {"range", Json{{"start", pos(0, 0)}, {"end", pos(2, 0)}}}};
    const auto hints = inlay_hints(session, params);
    assert(hints.size() == 2);
    for (const auto& hint : hints) {
        assert(!hint.contains("tooltip"));
        assert(hint.at("data").at("uri") == uri);
        assert(hint.at("data").at("snapshot") == 7);
        assert(hint.at("data").at("version") == 3);
    }
    assert(resolve_inlay_hint(session, hints.at(0)).at("tooltip") == "Deduced type: int");
    assert(resolve_inlay_hint(session, hints.at(1)).at("tooltip") == "Parameter: count");
    auto modified = hints.at(1);
    modified["tooltip"] = "untrusted";
    modified["data"]["origin"] = "untrusted";
    assert(resolve_inlay_hint(session, modified).at("tooltip") == "Parameter: count");
    modified = hints.at(1);
    modified["label"] = "other:";
    expect_resolve_fault(session, modified, -32602);
    modified = hints.at(1);
    modified["position"] = pos(1, 3);
    expect_resolve_fault(session, modified, -32602);
    modified = hints.at(1);
    modified["kind"] = 1;
    expect_resolve_fault(session, modified, -32602);
    modified = hints.at(1);
    modified["data"].erase("snapshot");
    expect_resolve_fault(session, modified, -32602);
    modified = hints.at(1);
    modified["position"]["character"] = -1;
    expect_resolve_fault(session, modified, -32602);
    expect_resolve_fault(session, Json::object(), -32602);
    ++session.snapshot;
    expect_resolve_fault(session, hints.at(0), -32801);
    --session.snapshot;
    session.documents[uri]["version"] = 4;
    expect_resolve_fault(session, hints.at(0), -32801);
    session.documents[uri] = document();
    session.provider_facts["documents"][uri]["sourceText"] = "different";
    expect_resolve_fault(session, hints.at(0), -32801);
    session.provider_facts["documents"][uri].erase("sourceText");
    session.documents.erase(uri);
    expect_resolve_fault(session, hints.at(0), -32801);
}
void test_native_tooltip() {
    Session session;
    const string uri = "file:///inlay-native.cpp";
    session.documents[uri] = document();
    auto data = facts();
    data["sourceText"] = document()["text"];
    session.provider_facts["snapshot"] = session.snapshot;
    data.erase("autoTypes");
    data["types"] = Json::array({Json{{"range", span(0, 0, 4)}, {"computed", Json{
        {"kind", "cx.native-type/1"}, {"spelling", "int"}, {"provider", "test"}, {"origin", "auto"}
    }}}});
    session.provider_facts["documents"][uri] = data;
    const Json params{{"textDocument", Json{{"uri", uri}}},
        {"range", Json{{"start", pos(0, 0)}, {"end", pos(2, 0)}}}};
    const auto eager = inlay_hints(session, params).at(0);
    assert(eager.at("tooltip") == "Explicit test type observation");
    assert(eager.at("data").at("provider") == "test");
    session.client_capabilities = Json{{"textDocument", Json{{"inlayHint", Json{
        {"resolveSupport", Json{{"properties", Json::array({"tooltip"})}}}
    }}}}};
    const auto deferred = inlay_hints(session, params).at(0);
    assert(!deferred.contains("tooltip"));
    const auto resolved = resolve_inlay_hint(session, deferred);
    assert(resolved.at("tooltip") == eager.at("tooltip"));
    assert(resolved.at("paddingLeft") == true);

    // A generic autoType and explicit computed observation can project to
    // one hint. Keep its count/order but preserve explicit provenance.
    data["autoTypes"] = facts().at("autoTypes");
    auto distinct = data["types"][0];
    distinct["computed"]["spelling"] = "long";
    auto other = data["types"][0];
    other["computed"]["provider"] = "other";
    data["types"].insert(data["types"].begin(), distinct);
    data["types"].push_back(other);
    session.provider_facts["documents"][uri] = data;
    session.client_capabilities = Json::object();
    auto one = inlay_hints(session, params, 1);
    assert(one.size() == 1 && one[0]["label"] == ": int");
    assert(one[0].at("tooltip") == "Explicit test type observation");
    assert(one[0].at("data").at("provider") == "test");
    auto all = inlay_hints(session, params, 10);
    assert(all.size() == 3 && all[0] == one[0] && all[1]["label"] == ": long" && all[2]["label"] == "count:");
    session.client_capabilities = Json{{"textDocument", Json{{"inlayHint", Json{
        {"resolveSupport", Json{{"properties", Json::array({"tooltip"})}}}
    }}}}};
    const auto only = inlay_hints(session, params, 1);
    assert(only.size() == 1 && !only[0].contains("tooltip"));
    assert(resolve_inlay_hint(session, only[0]).at("tooltip") == "Explicit test type observation");
}
void test_native_cpp_spelling() {
    Session session;
    const string uri = "file:///inlay-cpp.cpp";
    session.documents[uri] = document();
    auto data = facts();
    data["sourceText"] = document()["text"];
    session.provider_facts["snapshot"] = session.snapshot;
    data.erase("autoTypes");
    data["types"] = Json::array({Json{{"range", span(0, 0, 4)}, {"computed", Json{
        {"kind", "cx.native-type/1"}, {"spelling", "legacy_type"}, {"cppSpelling", "int const*"},
        {"provider", "cxc"}, {"origin", "auto"}
    }}}});
    session.provider_facts["documents"][uri] = data;
    const Json params{{"textDocument", Json{{"uri", uri}}},
        {"range", Json{{"start", pos(0, 0)}, {"end", pos(2, 0)}}}};
    auto eager = inlay_hints(session, params).at(0);
    assert(eager.at("label") == ": int const*");
    session.client_capabilities = Json{{"textDocument", Json{{"inlayHint", Json{
        {"resolveSupport", Json{{"properties", Json::array({"tooltip"})}}}
    }}}}};
    const auto deferred = inlay_hints(session, params).at(0);
    assert(deferred.at("label") == eager.at("label"));
    assert(resolve_inlay_hint(session, deferred).at("label") == eager.at("label"));
    auto& type = session.provider_facts["documents"][uri]["types"][0]["computed"];
    type.erase("spelling");
    assert(inlay_hints(session, params).at(0).at("label") == ": int const*");
    type["spelling"] = "legacy_type";
    type["cppSpelling"] = "";
    assert(inlay_hints(session, params).at(0).at("label") == ": legacy_type");
}
} // namespace

int main() {
    test_explicit_facts_and_range();
    test_missing_and_invalid_facts();
    test_session_freshness();
    test_utf16_clamping();
    test_resolve();
    test_native_tooltip();
    test_native_cpp_spelling();
}
