// SPDX-License-Identifier: Apache-2.0
#include "editor_lint_fix_action.hpp"
#include "editor_workspace_edits.hpp"
#include <cassert>
#include <string>
#include <vector>

using namespace cx;
using namespace cx::editor;

int main() {
    string rule;
    for (const auto& entry : lint::rules()) {
        if (entry.supports_fix && lint::selected(entry.id, {})) {
            rule = string(entry.id);
            break;
        }
    }
    assert(!rule.empty());
    const string uri = "file:///fixture.cpp";
    // The supplementary character occupies four UTF-8 bytes and two UTF-16 units.
    const string text = "\xF0\x9F\x98\x80" "abc\n";
    const Json document{{"text", text}, {"version", 17}};
    const Json configuration = Json::object();
    const Json request{
        {"textDocument", {{"uri", uri}}},
        {"range", {{"start", {{"line", 0}, {"character", 2}}},
                   {"end", {{"line", 0}, {"character", 3}}}}},
        {"context", {{"diagnostics", Json::array()}}}
    };
    lint::Finding finding{rule, "Example", lint::Severity::warning, 4, 1,
                          lint::Edit{4, 1, "A"}};
    std::vector<lint::Finding> findings{finding};
    auto actions = editor_lint_fix_actions(uri, document, configuration, findings, request);
    assert(actions.size() == 1);
    assert(actions[0]["kind"] == "quickfix");
    const auto& change = actions[0]["edit"]["documentChanges"][0];
    assert(change["textDocument"]["uri"] == uri);
    assert(change["textDocument"]["version"] == 17);
    assert(change["edits"][0]["newText"] == "A");
    assert(change["edits"][0]["range"] == request["range"]);
    assert(actions[0]["diagnostics"][0]["code"] == rule);
    const Json documents{{uri, document}};
    assert(plan_workspace_edit(actions[0]["edit"], documents)["documentChanges"].size() == 1);
    assert(document["text"] == text);

    const string ignored_text = "f();\n";
    const Json ignored_document{{"text", ignored_text}, {"version", 18}};
    const Json ignored_request{
        {"textDocument", {{"uri", uri}}},
        {"range", {{"start", {{"line", 0}, {"character", 0}}},
                   {"end", {{"line", 0}, {"character", 3}}}}},
        {"context", {{"diagnostics", Json::array()}}}
    };
    lint::Finding ignored{"cx.ignored-result", "nodiscard result is ignored",
                          lint::Severity::warning, 0, 3,
                          lint::Edit{0, 4, "(void)(f());"}};
    std::vector<lint::Finding> ignored_findings{ignored};
    auto ignored_actions = editor_lint_fix_actions(uri, ignored_document, configuration,
                                                    ignored_findings, ignored_request);
    assert(ignored_actions.size() == 1);
    assert(ignored_actions[0]["title"].get<string>().find("cx.ignored-result") != string::npos);
    assert(ignored_actions[0]["edit"]["documentChanges"][0]["textDocument"]["version"] == 18);
    assert(ignored_actions[0]["edit"]["documentChanges"][0]["edits"][0]["newText"] == "(void)(f());");

    auto disabled = Json{{"cxlsp", {{"lint", {{"enabled", false}}}}}};
    assert(editor_lint_fix_actions(uri, document, disabled, findings, request).empty());
    auto other_kind = request;
    other_kind["context"]["only"] = Json::array({"refactor"});
    assert(editor_lint_fix_actions(uri, document, configuration, findings, other_kind).empty());
    other_kind["context"]["only"] = Json::array({"quickfix"});
    assert(editor_lint_fix_actions(uri, document, configuration, findings, other_kind).size() == 1);

    auto outside = request;
    outside["range"]["start"]["character"] = 5;
    outside["range"]["end"]["character"] = 5;
    assert(editor_lint_fix_actions(uri, document, configuration, findings, outside).empty());
    // Nonempty neighboring selection must not offer this diagnostic's fix.
    auto after=request;
    after["range"]["start"]["character"]=3;
    after["range"]["end"]["character"]=4;
    assert(editor_lint_fix_actions(uri,document,configuration,findings,after).empty());
    auto before=request;
    before["range"]["start"]["character"]=0;
    before["range"]["end"]["character"]=2;
    assert(editor_lint_fix_actions(uri,document,configuration,findings,before).empty());
    // Preserve point selection at the diagnostic boundary and insertion
    // findings at EOF; the user may request a fix at an empty selection.
    auto caret=request;
    caret["range"]["start"]["character"]=3;
    assert(editor_lint_fix_actions(uri,document,configuration,findings,caret).size()==1);
    const Json insert_doc={{"text","abc"},{"version",20}};
    const Json insert_req={{"textDocument",{{"uri",uri}}},{"range",{{"start",{{"line",0},{"character",3}}},{"end",{{"line",0},{"character",3}}}}}};
    const std::vector<lint::Finding> insertion{{"cx.style.final-newline","Add final newline",lint::Severity::warning,3,0,lint::Edit{3,0,"\n"}}};
    const auto insert_action=editor_lint_fix_actions(uri,insert_doc,configuration,insertion,insert_req);
    assert(insert_action.size()==1 && insert_action[0]["edit"]["documentChanges"][0]["edits"][0]["range"]==insert_req["range"]);
    auto requested=request;
    requested["textDocument"]["uri"]="file://localhost/fixture.cpp";
    requested["textDocument"]["version"]=17;
    auto aliased=editor_lint_fix_actions(uri,document,configuration,findings,requested);
    assert(aliased==actions); // canonical current URI, same versioned edit
    requested["textDocument"]["version"]=16;
    assert(editor_lint_fix_actions(uri,document,configuration,findings,requested).empty());
    requested["textDocument"]["version"]=17.0;
    assert(editor_lint_fix_actions(uri,document,configuration,findings,requested).empty());
    requested["textDocument"]["version"]=17;
    requested["textDocument"]["uri"]="file:///other.cpp";
    assert(editor_lint_fix_actions(uri,document,configuration,findings,requested).empty());
    requested["textDocument"]["uri"]=nullptr;
    assert(editor_lint_fix_actions(uri,document,configuration,findings,requested).empty());
    auto missing = document;
    missing.erase("version");
    assert(editor_lint_fix_actions(uri, missing, configuration, findings, request).empty());

    findings.push_back(finding);
    assert(editor_lint_fix_actions(uri, document, configuration, findings, request).size() == 1);
    findings.back().edit->replacement = "different";
    assert(editor_lint_fix_actions(uri, document, configuration, findings, request).empty());

    findings = {finding};
    findings[0].edit.reset();
    assert(editor_lint_fix_actions(uri, document, configuration, findings, request).empty());
    findings[0].edit = lint::Edit{1, 1, "x"};
    assert(editor_lint_fix_actions(uri, document, configuration, findings, request).empty());
    findings[0].edit = lint::Edit{text.size(), 1, "x"};
    assert(editor_lint_fix_actions(uri, document, configuration, findings, request).empty());
    findings[0].edit = lint::Edit{4, 1, "a"};
    assert(editor_lint_fix_actions(uri, document, configuration, findings, request).empty());
    findings[0] = finding;
    findings[0].rule = "unknown-rule";
    assert(editor_lint_fix_actions(uri, document, configuration, findings, request).empty());
}
