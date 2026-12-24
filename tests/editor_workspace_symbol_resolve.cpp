// SPDX-License-Identifier: Apache-2.0
#include "editor_advanced_test.hpp"
using namespace cx;
using namespace cx::editor;
using namespace cx::editor::test;
int main() { return run([] {
    Client client;
    client.session.client_capabilities["workspace"]["symbol"]["resolveSupport"]["properties"] = Json::array({"location.range"});
    const auto uri = client.uri("workspace-overloads.cpp");
    const string text = "namespace outer {\nint run(int value) { return value; }\nint run(double value) { return 1; }\n}\n";
    client.open(uri, text, 7);
    const auto first = text.find("int run"), second = text.find("int run", first+1);
    const auto make = [&](std::size_t begin, const char* id) {
        return Json{{"name", "run"}, {"kind", 12}, {"identity", {{"provider", "typed-fixture"}, {"id", id}}},
            {"range", range(text, begin, text.find('\n', begin))}, {"selectionRange", range(text, begin+4, begin+7)}};
    };
    const Json parent{{"name", "outer"}, {"kind", 3}, {"symbolId", "namespace:outer"}, {"range", range(text, 0, text.size()-1)},
        {"children", Json::array({make(first, "run:int"), make(second, "run:double")})}};
    client.import_facts(typed(uri, 7, Json::array({parent})));
    const auto found = client.request("workspace/symbol", {{"query", "run"}});
    require(found.size() == 2, "workspace search retains same-name overload identities");
    require(found[0].at("location").contains("uri") && !found[0].at("location").contains("range"), "client-advertised location.range resolution enables lazy current provider locations");
    const auto one = client.request("workspaceSymbol/resolve", found[0]);
    const auto two = client.request("workspaceSymbol/resolve", found[1]);
    require(one["location"]["range"] == range(text, first, text.find('\n', first)), "first explicit identity resolves its own nested provider declaration");
    require(two["location"]["range"] == range(text, second, text.find('\n', second)), "second overload does not resolve by its shared name");
    require(one["data"]["identity"] != two["data"]["identity"], "resolution keeps provider identity and declaration path separate");
    auto wrong = found[0]; wrong["name"] = "other";
    require(client.error("workspaceSymbol/resolve", wrong)["code"] == -32602, "changed request name cannot replace the selected provider symbol");
    client.session.client_capabilities["workspace"]["symbol"].erase("resolveSupport");
    const auto eager = client.request("workspace/symbol", {{"query", "run"}});
    require(eager.size() == 2 && eager[0].at("location").contains("range"), "clients without lazy-location support keep complete ordinary locations");
    client.change(uri, text, 8);
    require(client.error("workspaceSymbol/resolve", found[0])["code"] == -32802, "a previous workspace snapshot cannot resolve a current symbol");
    const auto lexical = client.request("workspace/symbol", {{"query", "run"}});
    for (const auto& item : lexical) require(item.at("location").contains("range") && !item.contains("data"), "local lexical symbols retain full source locations without invented compiler identities");
    require(cxlsp_capabilities(client.session).at("workspaceSymbolProvider").at("resolveProvider") == true, "workspace resolver is declared with its actual handler");
}); }
