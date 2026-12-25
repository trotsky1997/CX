// SPDX-License-Identifier: Apache-2.0
#include "editor_protocol.hpp"
#include <cassert>

using namespace cx;
using namespace cx::editor;

static Json pos(unsigned line, unsigned character) {
    return {{"line", line}, {"character", character}};
}
static Json edit(Json start, Json end, unsigned units, const string& replacement) {
    return {{"range", {{"start", start}, {"end", end}}},
            {"rangeLength", units}, {"text", replacement}};
}

int main() {
    Session s;
    const string uri = "file:///change.cpp";
    const string text = "a\xf0\x9f\x98\x80\r\nz";
    workspace_operation(s, "textDocument/didOpen", {{"textDocument",
        {{"uri", uri}, {"languageId", "cpp"}, {"version", 1}, {"text", text}}}});
    const auto before = s.snapshot;
    auto request = [&](Json changes) {
        return workspace_operation(s, "textDocument/didChange", {
            {"textDocument", {{"uri", uri}, {"version", 2}}}, {"contentChanges", changes}});
    };
    bool rejected = false;
    try {
        request(Json::array({edit(pos(0,1),pos(1,0),4,"Q"),
                             edit(pos(0,2),pos(0,3),2,"X")}));
    } catch (const RpcFault& f) { rejected = f.code == -32602; }
    assert(rejected);
    assert(s.documents[uri]["version"] == 1 && s.documents[uri]["text"] == text);
    assert(s.snapshot == before);
    request(Json::array({edit(pos(0,1),pos(1,0),4,"Q"),
                         edit(pos(0,2),pos(0,3),1,"X")}));
    assert(s.documents[uri]["text"] == "aQX");
    assert(s.documents[uri]["version"] == 2 && s.snapshot == before + 1);
    return 0;
}
