// SPDX-License-Identifier: Apache-2.0
#include "../src/editor_protocol.hpp"

#include <cassert>
#include <string>

int main() {
    using namespace cx;
    using namespace cx::editor;

    Session session;
    session.root = Path{};
    session.snapshot = 41;
    const string uri = "file:///workspace/main.py";
    const Json range = {
        {"start", {{"line", 3}, {"character", 4}}},
        {"end",   {{"line", 3}, {"character", 9}}}
    };
    const Json wanted = {"start", 3, "end", 9};
    session.documents[uri] = {{"languageId", "python"}, {"version", 7}};
    session.facts = {
        {"format", "cx-editor-facts/1"}, {"snapshot", 41},
        {"documents", {{uri, {
            {"language", "python"}, {"version", 7}, {"snapshot", 41},
            {"types", Json::array({
                {{"range", {{{"start", {{"line", 3}, {"character", 4}}},
                             {"end", {{"line", 3}, {"character", 9}}}}},
                 {"computed", wanted}, {"declared", "builtins.int"},
                 {"expected", "builtins.str"}},
                {{"range", {{{"start", {{"line", 3}, {"character", 3}}},
                             {"end", {{"line", 3}, {"character", 9}}}}},
                 {"computed", "wrong-range"}}
            })},
            {"imports", Json::array({
                {{"moduleName", "pkg.mod"}, {"resolvedUri", "file:///workspace/pkg/mod.py"}}
            })}
        }}}},
        {"pythonSearchPaths", {{uri, Json::array({"/workspace", "/workspace/vendor"})}}},
        {"imports", {{uri, {{"pkg.mod", "file:///workspace/pkg/mod.py"}}}}
    };

    assert(tsp_request(session, "typeServer/getSupportedProtocolVersion", nullptr) == "0.4.1");
    assert(tsp_request(session, "typeServer/getSnapshot", Json::object()) == 41);
    const Json arg = {{"uri", uri}, {"range", range}};
    const Json query = {{"snapshot", 41}, {"arg", arg}};
    assert(tsp_request(session, "typeServer/getComputedType", query) == wanted);
    assert(tsp_request(session, "typeServer/getDeclaredType", query) == "builtins.int");
    assert(tsp_request(session, "typeServer/getExpectedType", query) == "builtins.str");
    assert(tsp_request(session, "typeServer/getComputedType",
                       {{"snapshot", 41}, {"arg", {{"uri", uri}, {"range", {
                           {"start", {{"line", 3}, {"character", 3}}},
                           {"end", {{"line", 3}, {"character", 9}}}
                       }}}}}).is_null());

    const Json paths = {{"snapshot", 41}, {"fromUri", uri}};
    assert(tsp_request(session, "typeServer/getPythonSearchPaths", paths) ==
           Json::array({"/workspace", "/workspace/vendor"}));
    const Json resolve = {{"snapshot", 41}, {"sourceUri", uri},
                          {"moduleDescriptor", {{"nameParts", Json::array({"pkg", "mod"})}}}};
    assert(tsp_request(session, "typeServer/resolveImport", resolve) ==
           "file:///workspace/pkg/mod.py");

    bool stale = false;
    try {
        tsp_request(session, "typeServer/getComputedType", {{"snapshot", 40}, {"arg", arg}});
    } catch (const RpcFault& fault) {
        stale = fault.code == -32802 && fault.data.value("requestedSnapshot", 0) == 40 &&
                fault.data.value("currentSnapshot", 0) == 41;
    }
    assert(stale);
    bool invalid_handle = false;
    try {
        tsp_request(session, "typeServer/getDeclaredType",
                    {{"snapshot", 41}, {"arg", {{"node", 9}}}});
    } catch (const RpcFault& fault) {
        invalid_handle = fault.code == -32602;
    }
    assert(invalid_handle);

    session.snapshot = 42; // A changed snapshot invalidates previously generated facts.
    stale = false;
    try {
        tsp_request(session, "typeServer/getPythonSearchPaths", paths);
    } catch (const RpcFault& fault) {
        stale = fault.code == -32802;
    }
    assert(stale);

    Session cpp;
    cpp.snapshot = 5;
    cpp.facts = {{"language", "cpp"}};
    assert(tsp_request(cpp, "typeServer/getComputedType",
                       {{"snapshot", 5}, {"arg", arg}}).is_null());
    return 0;
}
