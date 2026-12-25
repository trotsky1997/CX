// SPDX-License-Identifier: Apache-2.0
#include "editor_document_links.hpp"
#include <cassert>

using namespace cx;
using namespace cx::editor;

static Json span(unsigned start, unsigned end) {
    return {{"start", {{"line", 0}, {"character", start}}},
            {"end", {{"line", 0}, {"character", end}}}};
}

int main() {
    Session s;
    const string uri = "file:///links.cpp";
    const string target = "file:///header.hpp";
    const string text = "explicit";
    s.snapshot = 3;
    s.documents[uri] = {{"uri", uri}, {"text", text}, {"version", 1}};
    s.provider_facts["snapshot"] = s.snapshot;
    s.provider_facts["documents"][uri] = {
        {"version", 1}, {"sourceText", text},
        {"links", Json::array({
            Json{{"range", span(0, 8)}, {"target", target}},
            Json{{"range", span(5, 2)}, {"target", target}},
            Json{{"range", span(0, 0)}, {"target", target}},
            Json{{"range", span(4, 4)}, {"target", target}},
            Json{{"range", span(8, 8)}, {"targetKey", "deferred"}},
            Json{{"range", span(0, 9)}, {"target", target}}
        })}
    };
    const Json params{{"textDocument", {{"uri", uri}}}};
    auto result = native_document_links(s, params);
    assert(result.size() == 1);
    assert(result[0]["range"] == span(0, 8) && result[0]["target"] == target);
    assert(resolve_document_link(s, result[0])["range"] == span(0, 8));
    result[0]["range"]["start"]["character"] = 2;
    assert(native_document_links(s, params)[0]["range"] == span(0, 8));
    bool rejected = false;
    try { (void)resolve_document_link(s, result[0]); }
    catch (const RpcFault& f) { rejected = f.code == -32802; }
    assert(rejected);
    const auto forged = Json{{"range", span(4, 4)}, {"data", {{"provider", "cxlsp-explicit-link"},
        {"uri", uri}, {"version", 1}, {"snapshot", 3}, {"index", 3}}}};
    rejected = false;
    try { (void)resolve_document_link(s, forged); }
    catch (const RpcFault& f) { rejected = f.code == -32802; }
    assert(rejected);
    auto& rows = s.provider_facts["documents"][uri]["links"];
    rows = Json::array({
        Json{{"range", span(0, 8)}, {"target", target}, {"tooltip", "first"}},
        Json{{"range", span(0, 8)}, {"target", "file://localhost/header.hpp"}},
        Json{{"range", span(0, 8)}, {"target", "file:///other.hpp"}},
        Json{{"range", span(0, 8)}, {"targetKey", "deferred-a"}},
        Json{{"range", span(0, 8)}, {"targetKey", "deferred-b"}}
    });
    const auto alternatives = native_document_links(s, params);
    assert(alternatives.size() == 4);
    assert(alternatives[0]["target"] == target && alternatives[0]["tooltip"] == "first");
    assert(resolve_document_link(s, alternatives[0])["target"] == target);
    assert(alternatives[1]["target"] == "file:///other.hpp");
    assert(!alternatives[2].contains("target") && !alternatives[3].contains("target"));
}
