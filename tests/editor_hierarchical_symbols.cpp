// SPDX-License-Identifier: Apache-2.0
#include "editor_hierarchical_symbols.hpp"
#include <cassert>

using cx::Json;
using cx::string;
using namespace cx::editor;
namespace {
Json pos(int line, int character) {
    return {{"line", line}, {"character", character}};
}
Json range(int sl, int sc, int el, int ec) {
    return {{"start", pos(sl, sc)}, {"end", pos(el, ec)}};
}
Json symbol(const char* id, const char* name, int kind, Json extent, Json selection, Json parent = nullptr) {
    return {{"id", id}, {"name", name}, {"kind", kind}, {"range", extent},
            {"selectionRange", selection}, {"parentId", parent}};
}
const string uri = "file:///symbols.cx";
Json request() { return {{"textDocument", {{"uri", uri}}}}; }
Session fixture() {
    Session s;
    const string text = "namespace N {\r\nclass C {\r\nmember m;\r\n}\r\n}\r\n";
    s.documents[uri] = {{"version", 7}, {"text", text}};
    s.snapshot = 12;
    s.provider_facts = {{"snapshot", 12}, {"documents", Json::object()}};
    auto& f = s.provider_facts["documents"][uri];
    f = {{"version", 7}, {"sourceText", text}, {"symbols", Json::array()}};
    // Deliberately put children before parents.
    f["symbols"].push_back(symbol("m", "m", 8, range(2,0,2,9), range(2,7,2,8), "c"));
    f["symbols"].push_back(symbol("c", "C", 5, range(1,0,3,1), range(1,6,1,7), "n"));
    f["symbols"].push_back(symbol("n", "N", 3, range(0,0,4,1), range(0,10,0,11)));
    s.client_capabilities = {{"textDocument", {{"documentSymbol", {{"hierarchicalDocumentSymbolSupport", true}}}}}};
    return s;
}
void nested_and_flat() {
    auto s = fixture();
    Json r = native_document_symbols(s, request());
    assert(r.size() == 1);
    assert(r[0]["name"] == "N");
    assert(r[0]["children"][0]["name"] == "C");
    assert(r[0]["children"][0]["children"][0]["name"] == "m");
    assert(!r[0].contains("id"));
    s.client_capabilities = Json::object();
    r = native_document_symbols(s, request());
    assert(r.size() == 3);
    assert(r[0]["containerName"] == "C");
    assert(r[0]["location"]["uri"] == uri);
    assert(!r[0].contains("children"));
}
void stale_versions() {
    auto s = fixture();
    s.documents[uri]["version"] = 8;
    assert(native_document_symbols(s, request()).empty());
    auto req = request();
    req["textDocument"]["version"] = 7;
    bool stale = false;
    try { native_document_symbols(s, req); }
    catch (const RpcFault& e) { stale = e.code == -32802; }
    assert(stale);
    s = fixture();
    s.snapshot = 13;
    assert(native_document_symbols(s, request()).empty());
    s = fixture();
    s.documents[uri]["text"] = "changed";
    assert(native_document_symbols(s, request()).empty());
}
void no_name_inference() {
    auto s = fixture();
    auto& a = s.provider_facts["documents"][uri]["symbols"];
    a[0]["name"] = "N.C.m";
    a[0]["parentId"] = nullptr;
    a[1]["name"] = "N.C";
    a[1]["parentId"] = nullptr;
    Json r = native_document_symbols(s, request());
    assert(r.size() == 3);
    for (const auto& item : r) assert(!item.contains("children"));
    a[0]["parentId"] = "missing";
    r = native_document_symbols(s, request());
    assert(r.size() == 2);
}
void invalid_graphs() {
    auto s = fixture();
    auto& a = s.provider_facts["documents"][uri]["symbols"];
    a[2]["parentId"] = "m";
    assert(native_document_symbols(s, request()).empty());
    s = fixture();
    auto& b = s.provider_facts["documents"][uri]["symbols"];
    b.push_back(b[1]);
    Json r = native_document_symbols(s, request());
    assert(r.size() == 1 && r[0]["name"] == "N" && !r[0].contains("children"));
    s = fixture();
    s.provider_facts["documents"][uri]["symbols"][0]["range"] = range(0,0,2,9);
    r = native_document_symbols(s, request());
    assert(r.size() == 1 && !r[0]["children"][0].contains("children"));
}
void optional_identity_and_metadata() {
    auto s = fixture();
    auto& symbols = s.provider_facts["documents"][uri]["symbols"];
    symbols[0]["uri"] = uri;
    symbols[0]["version"] = 7;
    symbols[0]["detail"] = "member type";
    symbols[0]["deprecated"] = true;
    auto r = native_document_symbols(s, request());
    assert(r[0]["children"][0]["children"][0]["detail"] == "member type");
    assert(r[0]["children"][0]["children"][0]["deprecated"] == true);

    // Another document cannot supply the parent of a current symbol.
    symbols[1]["uri"] = "file:///other.cx";
    r = native_document_symbols(s, request());
    assert(r.size() == 1 && r[0]["name"] == "N" && !r[0].contains("children"));
    symbols[1]["uri"] = uri;
    symbols[1]["version"] = 6;
    r = native_document_symbols(s, request());
    assert(r.size() == 1 && !r[0].contains("children"));
    symbols[1]["version"] = 7;
    r = native_document_symbols(s, request());
    assert(r[0]["children"][0]["children"][0]["name"] == "m");

    // Even a malformed duplicate parent ID makes ancestry ambiguous.
    symbols.push_back(Json{{"id", "c"}});
    r = native_document_symbols(s, request());
    assert(r.size() == 1 && r[0]["name"] == "N" && !r[0].contains("children"));
    s.client_capabilities = Json::object();
    r = native_document_symbols(s, request());
    assert(r.size() == 1 && r[0]["location"]["uri"] == uri);
}
void deprecated_tags_when_supported() {
    auto s = fixture();
    auto& symbols = s.provider_facts["documents"][uri]["symbols"];
    symbols[0]["deprecated"] = true;
    symbols[1]["deprecated"] = false;
    auto& cap = s.client_capabilities["textDocument"]["documentSymbol"];
    cap["tagSupport"] = {{"valueSet", Json::array({1})}};
    auto r = native_document_symbols(s, request());
    assert(r[0]["children"][0]["children"][0].at("tags") == Json::array({1}));
    assert(r[0]["children"][0]["children"][0]["deprecated"] == true);
    assert(!r[0]["children"][0].contains("tags") && r[0]["children"][0]["deprecated"] == false);
    assert(!r[0].contains("tags"));
    cap["hierarchicalDocumentSymbolSupport"] = false;
    r = native_document_symbols(s, request());
    assert(r[0].at("tags") == Json::array({1}));
    assert(r[0]["deprecated"] == true && r[1]["deprecated"] == false);
    assert(!r[1].contains("tags") && !r[2].contains("tags"));
    for (const auto& unsupported : {Json::array(), Json::array({2}), Json::array({1.0}), Json("1"), Json()}) {
        cap["tagSupport"]["valueSet"] = unsupported;
        r = native_document_symbols(s, request());
        assert(!r[0].contains("tags") && r[0]["deprecated"] == true);
    }
    cap.erase("tagSupport");
    r = native_document_symbols(s, request());
    assert(!r[0].contains("tags") && r[0]["deprecated"] == true);
}
void utf16_and_selection() {
    auto s = fixture();
    const string text = "a\xf0\x9f\x98\x80" "b\r\nx";
    s.documents[uri]["text"] = text;
    auto& f = s.provider_facts["documents"][uri];
    f["sourceText"] = text;
    f["symbols"] = Json::array();
    f["symbols"].push_back(symbol("ok", "b", 13, range(0,0,0,4), range(0,3,0,4)));
    f["symbols"].push_back(symbol("split", "bad", 13, range(0,0,0,4), range(0,2,0,3)));
    f["symbols"].push_back(symbol("outside", "bad", 13, range(0,0,0,1), range(0,3,0,4)));
    f["symbols"].push_back(symbol("past", "bad", 13, range(0,0,0,5), range(0,0,0,1)));
    f["symbols"].push_back(symbol("line", "x", 13, range(1,0,1,1), range(1,0,1,1)));
    Json r = native_document_symbols(s, request());
    assert(r.size() == 2 && r[0]["name"] == "b" && r[1]["name"] == "x");
}
}
int main() {
    nested_and_flat();
    stale_versions();
    no_name_inference();
    invalid_graphs();
    utf16_and_selection();
    optional_identity_and_metadata();
    deprecated_tags_when_supported();
}
