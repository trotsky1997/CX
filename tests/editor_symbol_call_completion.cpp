// SPDX-License-Identifier: Apache-2.0
#include "editor_advanced_test.hpp"
using namespace cx;
using namespace cx::editor;
using namespace cx::editor::test;
namespace {
Json entry(const string& uri, const char* id, Json parameters, Json origin = nullptr) {
    return {{"identity", {{"provider", "explicit-provider"}, {"id", id}}}, {"name", "summation"}, {"kind", 12},
        {"textDocument", {{"uri", uri}, {"version", 7}}},
        {"completion", {{"label", "summation"}, {"detail", id}, {"insertText", "summation"}, {"call", {{"parameters", parameters}}}, {"origin", origin}}}};
}
void publish(Client& client, const string& uri, const string& text, Json rows, Json symbols = Json::array(), Json completions = Json::array()) {
    const auto version = client.session.documents.at(uri).at("version");
    Json facts{{"format", "cx-editor-facts/1"}, {"provider", "explicit-provider"}, {"snapshot", client.session.snapshot}, {"language", "cpp"},
        {"workspaceCompletions", std::move(rows)}, {"documents", {{uri, {{"version", version}, {"sourceText", text},
            {"language", "cpp"}, {"symbols", symbols}, {"completions", completions}}}}}};
    client.request("cx/updateFacts", {{"snapshot", client.session.snapshot}, {"facts", facts}});
}
Json complete(Client& client, const string& uri, const string& text, std::size_t offset) {
    return client.request("textDocument/completion", at(uri, text, offset));
}
Json semantic(const Json& result, const char* id) {
    for (const auto& item : result.at("items")) if (item.contains("data") && item.at("data").is_object() &&
        item.at("data").contains("identity") && item.at("data").at("identity").at("id") == id) return item;
    return nullptr;
}
}
int main() { return run([] {
    Client client;
    client.session.client_capabilities["textDocument"]["completion"]["completionItem"]["snippetSupport"] = true;
    const auto uri = client.uri("completion.cpp");
    const string text = "#include <base.hpp> // 😀\r\nint summation(int count);\r\nint main() { const char* marker = \"😀\"; su; }\r\n";
    client.open(uri, text, 7);
    const auto cursor = text.find("su;") + 2;
    auto first = entry(uri, "sum-two-arguments", Json::array({{{"name", "count"}}, {{"placeholder", "value}$\\"}}}),
        {{"kind", "header"}, {"name", "cx/math.hpp"}, {"style", "angle"}});
    auto second = entry(uri, "sum-one-argument", Json::array({{{"name", "values"}}}));
    publish(client, uri, text, Json::array({first, second}));
    const auto list = complete(client, uri, text, cursor);
    auto item = semantic(list, "sum-two-arguments");
    require(!item.is_null() && !semantic(list, "sum-one-argument").is_null(), "same label retains distinct real provider identities");
    require(item["kind"] == 3 && item["insertTextFormat"] == 2, "provider function kind and negotiated snippet capability reach normal completion");
    require(item["textEdit"]["newText"] == "summation(${1:count}, ${2:value\\}\\$\\\\})$0", "parameter placeholders escape snippet metacharacters as literal supplied labels");
    require(item["textEdit"]["range"] == range(text, cursor - 2, cursor), "main edit addresses the current UTF-16 identifier after a supplementary character");
    require(item["additionalTextEdits"][0]["newText"] == "#include <cx/math.hpp>\r\n" &&
        item["additionalTextEdits"][0]["range"]["start"] == Json{{"line", 1}, {"character", 0}}, "header insertion and current-buffer newline style are real");
    require(item["data"]["version"] == 7 && item["data"]["snapshot"] == client.session.snapshot && item["data"]["identity"]["provider"] == "explicit-provider",
        "result retains the actual symbol and target version/snapshot binding");
    client.session.client_capabilities["textDocument"]["completion"]["completionItem"]["snippetSupport"] = false;
    item = semantic(complete(client, uri, text, cursor), "sum-two-arguments");
    require(item["insertTextFormat"] == 1 && item["textEdit"]["newText"] == "summation", "non-snippet client receives a real identifier without parameter syntax");
    publish(client, uri, text, Json::array({first}), Json::array(), Json::array({
        {{"label", "summationLegacy"}, {"insertTextFormat", 2}, {"insertText", "summationLegacy(${1:value})"}}}));
    bool plain_legacy = false;
    for (const auto& candidate : complete(client, uri, text, cursor).at("items")) if (candidate.at("label") == "summationLegacy")
        plain_legacy = candidate.at("insertTextFormat") == 1 && candidate.at("insertText") == "summationLegacy";
    require(plain_legacy, "ordinary legacy provider snippets also honor the negotiated plain-text client");
    auto stale = first; stale["textDocument"]["version"] = 6;
    publish(client, uri, text, Json::array({stale}));
    require(semantic(complete(client, uri, text, cursor), "sum-two-arguments").is_null(), "stale per-document completion declaration cannot edit current text");
    publish(client, uri, text, Json::array({first}));
    client.session.documents[uri]["text"] = text + "different same-version buffer";
    require(semantic(complete(client, uri, text, cursor), "sum-two-arguments").is_null(), "equal version alone cannot authorize typed completion edits");
    client.session.documents[uri]["text"] = text;
    // A current document symbol's one supplied signature gives arity. Labels
    // are not parsed as source declarations; missing names become editor slots.
    const auto declared = text.find("summation");
    const Json symbol{{"name", "summation"}, {"symbolId", "current-function"}, {"kind", 12}, {"range", range(text, declared, declared + 9)},
        {"completion", {{"label", "summation"}}},
        {"signature", {{"signatures", Json::array({{{"label", "int summation(int count)"}, {"parameters", Json::array({{{"label", "int count"}}})}}})}}}};
    client.session.client_capabilities["textDocument"]["completion"]["completionItem"]["snippetSupport"] = true;
    publish(client, uri, text, Json::array(), Json::array({symbol}));
    item = semantic(complete(client, uri, text, cursor), "current-function");
    require(item["textEdit"]["newText"] == "summation(${1:arg1})$0", "signature arity uses an editable slot without inventing a parameter name from signature text");
    const string existing_call = "int main() { su(3); }\n";
    client.change(uri, existing_call, 8);
    first["textDocument"]["version"] = 8;
    publish(client, uri, existing_call, Json::array({first}));
    item = semantic(complete(client, uri, existing_call, existing_call.find("su(") + 2), "sum-two-arguments");
    require(item["textEdit"]["newText"] == "summation" && item["insertTextFormat"] == 1, "existing call parentheses are preserved");
    const string conditional = "#if FEATURE\n#include <cx/math.hpp>\n#endif\nint main() { su; }\n";
    client.change(uri, conditional, 9); first["textDocument"]["version"] = 9;
    publish(client, uri, conditional, Json::array({first}));
    require(semantic(complete(client, uri, conditional, conditional.find("su;") + 2), "sum-two-arguments").is_null(), "unsafe import placement does not return an unusable imported candidate");
    const string minimal = "su";
    client.change(uri, minimal, 10); first["textDocument"]["version"] = 10;
    publish(client, uri, minimal, Json::array({first}));
    item = semantic(complete(client, uri, minimal, 2), "sum-two-arguments");
    require(item["textEdit"]["newText"].get<string>().starts_with("#include <cx/math.hpp>\n") && !item.contains("additionalTextEdits"),
        "coincident main and import insertion becomes one non-overlapping edit");
    const string module = "export module app;\nvoid task() { su; }\n";
    client.change(uri, module, 11);
    first["textDocument"]["version"] = 11;
    second["textDocument"]["version"] = 11;
    second["completion"]["origin"] = {{"kind", "module"}, {"name", "cx.math"}};
    publish(client, uri, module, Json::array({first, second}));
    const auto module_list = complete(client, uri, module, module.find("su;") + 2);
    require(semantic(module_list, "sum-two-arguments").is_null(), "normal completion respects the missing global fragment for header origins");
    item = semantic(module_list, "sum-one-argument");
    require(item["additionalTextEdits"][0]["newText"] == "import cx.math;\n" && item["additionalTextEdits"][0]["range"]["start"]["line"] == 1,
        "normal CXLSP completion consumes an explicit module origin");
    const string comment = "// su hidden in a comment\nint main() {}\n";
    client.change(uri, comment, 12); second["textDocument"]["version"] = 12;
    publish(client, uri, comment, Json::array({second}));
    require(semantic(complete(client, uri, comment, comment.find("su") + 2), "sum-one-argument").is_null(), "ordinary source model keeps semantic call completion out of comments");
}); }
