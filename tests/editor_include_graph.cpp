// SPDX-License-Identifier: Apache-2.0
#include "editor_advanced_test.hpp"
using namespace cx;
using namespace cx::editor;
using namespace cx::editor::test;
int main() { return run([] {
    Client client;
    const auto main = client.uri("graph/main.cpp"), header = client.uri("graph/a.hpp"), module = client.uri("graph/real.cppm");
    const string source = "#include \"a.hpp\"\nimport actual.module;\n// import comment.fake;\nconst char* text = R\"raw(\n#include \"absent.hpp\"\nimport raw.fake;\n)raw\";\n";
    client.open(main, source, 1);
    client.open(header, "inline int header = 1;", 2);
    client.open(module, "export module actual.module;\n", 3);
    const auto graph = client.request("cx/includeGraph");
    require(graph["edges"].size() == 2 && graph["unresolved"].empty(), "source graph ignores comments/raw strings and resolves literal open-document relationships");
    require(graph["compilerDependencies"] == false && graph["edges"][0]["active"].is_null(), "syntax candidates do not claim preprocessing activity");
    require(graph["dependents"][header].size() == 1 && graph["dependents"][module].size() == 1, "reverse source relationships retained");
    const auto links = client.request("textDocument/documentLink", {{"textDocument", {{"uri", main}, {"version", 1}}}});
    require(links.size() == 2, "normal documentLink request uses actual source graph");
    client.change(main, "import absent.module;\n", 2);
    const auto changed = client.request("cx/includeGraph");
    require(changed["edges"].empty() && changed["unresolved"].size() == 1, "graph consumes current unsaved text");
}); }

