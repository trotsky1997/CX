// SPDX-License-Identifier: Apache-2.0
#include "editor_import_code_action.hpp"
#include <cassert>

// Link with the editor protocol and completion import planner implementations.
namespace {
using namespace cx::editor;

Json position(int line, int character) {
    return {{"line", line}, {"character", character}};
}

Json symbol_range(int line) {
    return {{"start", position(line, 0)}, {"end", position(line, 4)}};
}

Session make_session(const string& text, const Json& range, const Json& origin) {
    Session session;
    const string uri = "file:///test.cx";
    session.snapshot = 7;
    session.documents[uri] = {{"text", text}, {"version", 3}};
    session.provider_facts = {{"snapshot", 7}, {"documents", {
        {uri, {{"version", 3}, {"sourceText", text}, {"unresolvedSymbols", Json::array({
            {{"range", range}, {"origin", origin}}
        })}}}
    }}};
    return session;
}

Json request(const Json& range) {
    return {{"textDocument", {{"uri", "file:///test.cx"}}}, {"range", range},
        {"context", {{"diagnostics", Json::array()}}}};
}

void required_module_import() {
    auto range = symbol_range(0);
    auto session = make_session("List\n", range, {{"kind", "module"}, {"name", "collections"}});
    session.client_capabilities = {{"workspace", {{"workspaceEdit", {{"documentChanges", true}}}}}};
    const auto actions = editor_import_code_actions(session, request(range));
    assert(actions.size() == 1);
    assert(actions[0]["kind"] == "quickfix");
    const auto& change = actions[0]["edit"]["documentChanges"][0];
    assert(change["textDocument"]["version"] == 3);
    assert(change["textDocument"]["uri"] == "file:///test.cx");
    assert(change["edits"].is_array() && !change["edits"].empty());
    bool found = false;
    for (const auto& edit : change["edits"])
        if (edit["newText"].get<string>().find("collections") != string::npos) found = true;
    assert(found);
}

void existing_header_suppressed() {
    auto range = symbol_range(1);
    auto session = make_session("#include <stdio.h>\nFile\n", range,
        {{"kind", "header"}, {"name", "stdio.h"}, {"system", true}});
    assert(editor_import_code_actions(session, request(range)).empty());
}

void stale_provider_suppressed() {
    auto range = symbol_range(0);
    auto session = make_session("List\n", range, {{"kind", "module"}, {"name", "collections"}});
    session.provider_facts["documents"]["file:///test.cx"]["version"] = 2;
    assert(editor_import_code_actions(session, request(range)).empty());
    session.provider_facts["documents"]["file:///test.cx"]["version"] = 3;
    session.snapshot = 8;
    assert(editor_import_code_actions(session, request(range)).empty());
    session.snapshot = 7;
    session.documents["file:///test.cx"]["text"] = "Else\n";
    assert(editor_import_code_actions(session, request(range)).empty());
}

void filters_and_fallback() {
    auto range = symbol_range(0);
    auto session = make_session("List\n", range, {{"kind", "module"}, {"name", "collections"}});
    auto params = request(range);
    auto actions = editor_import_code_actions(session, params);
    assert(actions.size() == 1);
    assert(actions[0]["edit"]["changes"]["file:///test.cx"].is_array());
    params["context"]["only"] = Json::array({"refactor"});
    assert(editor_import_code_actions(session, params).empty());
    session.provider_facts["documents"]["file:///test.cx"]["unresolvedSymbols"][0]["range"] = symbol_range(4);
    assert(editor_import_code_actions(session, request(range)).empty());
}
} // namespace

int main() {
    required_module_import();
    existing_header_suppressed();
    stale_provider_suppressed();
    filters_and_fallback();
}
