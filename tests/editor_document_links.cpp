// SPDX-License-Identifier: Apache-2.0
#include "editor_advanced_test.hpp"
using namespace cx;
using namespace cx::editor;
using namespace cx::editor::test;
int main() { return run([] {
    Client client;
    const auto uri = client.uri("links.cpp"), header = client.uri("header.hpp"), module = client.uri("explicit-module.cppm");
    const string source = "#include \"header.hpp\"\nimport explicit_module;\n";
    client.open(header, "// current unsaved local header\n"); client.open(uri, source);
    const Json params{{"textDocument", {{"uri", uri}}}};
    const auto source_links = client.request("textDocument/documentLink", params);
    require(source_links.size() == 1 && source_links[0]["target"] == header, "ordinary include graph remains a real document link candidate");
    auto tampered = source_links[0]; tampered["target"] = module;
    require(client.request("documentLink/resolve", tampered)["target"] == header, "source link resolve rebuilds its actual open-document candidate");
    const auto begin = source.find("explicit_module");
    auto report = typed(uri, 1, Json::array());
    auto& facts = report["documents"][uri];
    facts["links"] = Json::array({{{"range", range(source, begin, begin+15)}, {"targetKey", "module:explicit"}, {"tooltip", "Explicit local compiler import"}}});
    facts["linkTargets"] = {{"module:explicit", module}};
    client.import_facts(report);
    const auto links = client.request("textDocument/documentLink", params);
    Json deferred;
    bool include_retained = false;
    for (const auto& link : links) {
        if (link.contains("target") && link["target"] == header) include_retained = true;
        if (link.at("range") == range(source, begin, begin+15)) deferred = link;
    }
    require(include_retained && deferred.is_object() && !deferred.contains("target"), "normal provider import retains an explicit deferred link beside source links");
    const auto resolved = client.request("documentLink/resolve", deferred);
    require(resolved["target"] == module && resolved["tooltip"] == "Explicit local compiler import", "resolve uses the bound provider target map without fetching or opening it");
    client.change(uri, source, 2);
    require(client.error("documentLink/resolve", deferred)["code"] == -32802, "deferred link from an old snapshot is rejected");
    require(client.error("documentLink/resolve", source_links[0])["code"] == -32802, "source graph links retain their snapshot binding too");
    auto current = typed(uri, 2, Json::array());
    current["documents"][uri]["links"] = Json::array({
        {{"range", range(source, begin, begin+15)}, {"target", module}},
        {{"range", range(source, begin, begin+15)}, {"target", header}},
        {{"range", range(source, begin, begin+15)}, {"targetKey", "unavailable"}}
    });
    client.import_facts(current);
    const auto alternatives = client.request("textDocument/documentLink", params);
    std::size_t explicit_count = 0;
    for (const auto& link : alternatives) if (link.at("range") == range(source, begin, begin+15)) {
        ++explicit_count;
        if (!link.contains("target")) require(client.error("documentLink/resolve", link)["code"] == -32803, "missing provider target has an explicit unavailable result");
    }
    require(explicit_count == 3, "distinct explicit link targets are retained without arbitrary same-range selection");
    const auto caps = cxlsp_capabilities(client.session);
    require(caps.at("documentLinkProvider").at("resolveProvider") == true, "document link resolve is declared on its real dispatch");
}); }
