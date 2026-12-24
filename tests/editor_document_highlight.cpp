// SPDX-License-Identifier: Apache-2.0
#include "editor_advanced_test.hpp"
using namespace cx;
using namespace cx::editor;
using namespace cx::editor::test;
int main() { return run([] {
    Client client;
    const auto uri = client.uri("highlight.cpp");
    const auto other = client.uri("other.cpp");
    const string text = "// 😀\nint value = 1; int f() { return value; } int value2 = value;\n";
    client.open(uri, text, 3);
    client.open(other, "int value = 0;\n", 8);
    const auto declaration = text.find("value");
    const auto first_use = text.find("value", declaration + 5);
    const auto second_use = text.rfind("value");
    const auto different = text.find("value2");
    const auto span = [&](std::size_t begin) { return range(text, begin, begin + 5); };
    Json symbols = Json::array({
        {{"name", "value"}, {"range", span(declaration)}, {"selectionRange", span(declaration)},
         {"identity", {{"provider", "compiler"}, {"id", "symbol:1"}}},
         {"references", Json::array({{{"uri", uri}, {"range", span(first_use)}, {"version", 3}},
                                      {{"uri", other}, {"range", range("int value = 0;\n", 4, 9)}, {"version", 8}}})}},
        {{"name", "value"}, {"range", span(different)}, {"selectionRange", range(text, different, different + 6)},
         {"identity", {{"provider", "compiler"}, {"id", "symbol:2"}}},
         {"references", Json::array({{{"uri", uri}, {"range", span(second_use)}, {"version", 2}}})}}
    });
    client.import_facts(typed(uri, 3, symbols));
    const auto highlights = client.request("textDocument/documentHighlight", at(uri, text, first_use + 1));
    require(highlights.size() == 2, "only current same-document compiler identity occurrences are highlighted");
    require(highlights[0]["kind"] == 1 && highlights[0]["range"] == span(declaration), "declaration is Text highlight and UTF-16 range follows emoji prefix");
    require(highlights[1]["range"] == span(first_use), "reference is returned in source order");
    require(client.request("textDocument/documentHighlight", at(uri, text, different + 1)).size() == 1,
        "same spelling under another compiler identity is excluded");
    const auto capabilities = cxlsp_capabilities(client.session);
    require(capabilities["documentHighlightProvider"] == true, "document highlight is advertised");
}); }
