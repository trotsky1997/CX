// SPDX-License-Identifier: Apache-2.0
#include "editor_advanced_test.hpp"
using namespace cx;
using namespace cx::editor;
using namespace cx::editor::test;
int main() { return run([] {
    Client client;
    const auto uri = client.uri("rename.cpp");
    const string text = "const char* marker = \"😀\"; int value = 1; int f() { int value = 2; return value; } int g() { return value; }\n";
    client.open(uri, text, 4);
    const auto global = text.find("value"), global_use = text.rfind("value");
    const auto shadow = text.find("value", global+5);
    const auto shadow_use = text.find("value", shadow+5);
    Json symbols = Json::array({
        {{"name", "value"}, {"kind", 13}, {"range", range(text, global, global+5)}, {"selectionRange", range(text, global, global+5)},
         {"identity", {{"provider", "typed-fixture"}, {"id", "global:1"}}},
         {"references", Json::array({{{"uri", uri}, {"range", range(text, global_use, global_use+5)}, {"version", 4}}})}},
        {{"name", "value"}, {"kind", 13}, {"range", range(text, shadow, shadow+5)},
         {"identity", {{"provider", "typed-fixture"}, {"id", "local:2"}}},
         {"references", Json::array({{{"uri", uri}, {"range", range(text, shadow_use, shadow_use+5)}, {"version", 4}}})}}
    });
    client.import_facts(typed(uri, 4, symbols));
    auto request = at(uri, text, global);
    require(client.request("textDocument/prepareRename", request)["placeholder"] == "value", "prepare consumes exact identifier span after UTF-16 text");
    request["newName"] = "renamed";
    const auto edit = client.request("textDocument/rename", request);
    require(edit["documentChanges"].size() == 1 && edit["documentChanges"][0]["textDocument"]["version"] == 4, "rename returns versioned document edits");
    const auto& changes = edit["documentChanges"][0]["edits"];
    require(changes.size() == 2, "same spelling in another compiler identity is excluded");
    require(changes[0]["range"] == range(text, global, global+5) && changes[1]["range"] == range(text, global_use, global_use+5), "only actual typed occurrences are edited");
    request["newName"] = "int";
    require(client.error("textDocument/rename", request)["code"] == -32602, "keywords cannot be replacement identifiers");
    client.change(uri, text+"\n", 5);
    request["newName"] = "newer";
    require(client.request("textDocument/rename", request).is_null(), "old identity cannot edit the new document version");
    Client lexical;
    lexical.open(uri, text, 4);
    require(lexical.request("textDocument/prepareRename", at(uri, text, global)).is_null(), "lexical same-name binding cannot manufacture compiler identity");
    Client mapped;
    const auto original_uri = mapped.uri("mapped.cpp2"), generated_uri = mapped.uri("mapped.generated.cpp");
    const string original = "main: () -> int = { value: int = 1; return value; }\n";
    const string generated = "int main() { int value = 1; return value; }\n";
    mapped.open(original_uri, original, 6);
    const auto declared_at = original.find("value"), use_at = original.rfind("value"), generated_use = generated.rfind("value");
    auto report = typed(original_uri, 6, Json::array({{
        {"name", "value"}, {"kind", 13}, {"range", range(original, declared_at, declared_at+5)},
        {"identity", {{"provider", "typed-fixture"}, {"id", "mapped:1"}}},
        {"references", Json::array({{{"uri", generated_uri}, {"range", range(generated, generated_use, generated_use+5)}, {"version", 99}}})}
    }}));
    report["language"] = "cpp2";
    report["sourceMaps"] = Json::array({{{"generatedUri", generated_uri}, {"generatedRange", range(generated, generated_use, generated_use+5)},
        {"originalUri", original_uri}, {"originalRange", range(original, use_at, use_at+5)}}});
    mapped.import_facts(report);
    auto rename = at(original_uri, original, declared_at); rename["newName"] = "renamed";
    const auto original_edit = mapped.request("textDocument/rename", rename);
    require(original_edit["documentChanges"].size() == 1 && original_edit["documentChanges"][0]["textDocument"]["uri"] == original_uri,
        "Cpp2 rename edits the exact mapped original document");
    require(original_edit["documentChanges"][0]["textDocument"]["version"] == 6 && original_edit["documentChanges"][0]["edits"].size() == 2,
        "generated version is not transplanted to original source edits");
}); }

