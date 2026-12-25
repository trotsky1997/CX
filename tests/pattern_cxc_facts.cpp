// SPDX-License-Identifier: Apache-2.0
#include "pattern_consumers.hpp"
#include "editor_protocol.hpp"
#include <cassert>
#include "editor_advanced_test.hpp"

int main() {
    using cx::Json;
    const auto normal = cx::cxc_editor_facts({{"format","cx-editor-facts/1"},{"provider","cxc"},
                                             {"language","cpp"},{"documents",Json::object()}});
    assert(normal.at("format") == "cx-editor-facts/1");
    const auto uri = cx::editor::document_file_uri(cx::fs::current_path() / "observations.cpp");
    const cx::string source = "\xf0\x9f\x98\x80 int x;";
    const Json range{{"start",{{"line",0},{"character",9}}},{"end",{{"line",0},{"character",10}}}};
    const Json invalid{{"start",{{"line",0},{"character",1}}},{"end",{{"line",0},{"character",2}}}};
    Json raw{{"provider","cxc"},{"language","cpp2"},{"snapshot",9},
             {"documents",{{uri,{{"text",source},{"version",3},{"encoding","byte"},
                {"types",Json::array({Json{{"range",range},{"kind",13},{"id","native-x"},{"type","int"}},
                                      Json{{"range",invalid},{"kind",13},{"id","unsupported"}}})}}}}}};
    raw["records"] = Json::array({Json{{"uri",uri},{"category","types"},{"encoding","utf16"},{"kind",13},
        {"range",{{"start",{{"line",0},{"character",7}}},{"end",{{"line",0},{"character",8}}}}},
        {"id","flat-x"},{"cx",{{"spelling","int"}}}}});
    const auto result = cx::cxc_editor_facts(raw);
    assert(result.at("snapshot") == 9 && result.at("language") == "cpp2");
    assert(result.at("unsupported").size() == 1);
    const auto& documents = result.at("documents");
    assert(documents.size() == 1);
    const auto item = documents.begin();
    assert(cx::editor::document_uri_key(item.key()) == uri);
    const auto& doc = item.value();
    assert(doc.at("sourceText") == source && doc.at("version") == 3);
    assert(doc.at("types").size() == 2);
    const auto& first = doc.at("types")[0];
    assert(first.at("id") == "native-x" && first.at("cx").at("type") == "int");
    assert(first.at("range").at("start").at("character") == 7);
    assert(first.at("range").at("end").at("character") == 8);
    assert(doc.at("types")[1].at("id") == "flat-x");
    // Byte offsets need source text; canonical UTF-16 coordinates do not.
    auto offsets = raw;
    auto& record = offsets["documents"][uri]["types"][0];
    record["range"] = {{"start", 9}, {"end", 10}};
    auto copy = cx::cxc_editor_facts(offsets);
    record["range"]["start"] = 0;
    assert(copy.at("documents").begin().value().at("types")[0].at("range") == first.at("range"));
    offsets["documents"][uri].erase("text");
    const auto missing = cx::cxc_editor_facts(offsets);
    const auto& remaining = missing.at("documents").begin().value().at("types");
    assert(remaining.size() == 1 && remaining[0].at("id") == "flat-x");
    assert(remaining[0].at("range") == first.at("range"));
    assert(missing.at("unsupported").size() == 2);
    // Cross-document provider metadata survives raw fact adaptation. The
    // normal completion consumer must respect the supplied current binding.
    cx::editor::test::Client client;
    const auto target = client.uri("consumer.cpp");
    const auto declaration = client.uri("provider.hpp");
    const cx::string consumerText = "/*😀*/ su";
    const cx::string declarationText = "int supplied();";
    client.open(target, consumerText, 7);
    client.open(declaration, declarationText, 2);
    const auto snapshot = client.session.snapshot;
    const Json row{{"identity", {{"provider","cxc"}, {"id","declared-supply"}}},
        {"name","supplied"}, {"kind",12}, {"textDocument", {{"uri",target}, {"version",7}}},
        {"completion", {{"label","supplied"}, {"insertText","supplied"}}}};
    const Json navigation{{"snapshot",snapshot},{"documents",Json::object()},
        {"occurrences",Json::array()},{"targets",Json::array()},{"relations",Json::array()}};
    Json multi{{"provider","cxc"},{"language","cpp"},{"snapshot",snapshot},
        {"workspaceCompletions",Json::array({row})},{"implementationNavigation",navigation},
        {"documents",{{target,{{"text",consumerText},{"version",7},{"encoding","byte"},
            {"types",Json::array({Json{{"kind",13},{"id","consumer"},
                {"range",{{"start",consumerText.size()-2},{"end",consumerText.size()}}}}})}}},
            {declaration,{{"text",declarationText},{"version",2},{"encoding","utf16"},
                {"types",Json::array({Json{{"kind",13},{"id","declaration"},
                    {"range",{{"start",{{"line",0},{"character",4}}},{"end",{{"line",0},{"character",12}}}}}}})}}}}}};
    const auto normalized = cx::cxc_editor_facts(multi);
    assert(normalized.at("workspaceCompletions") == multi.at("workspaceCompletions"));
    assert(normalized.at("implementationNavigation") == navigation);
    assert(normalized.at("documents").size() == 2);
    assert(normalized.at("documents").at(target).at("types")[0].at("range") ==
        cx::editor::test::range(consumerText, consumerText.size()-2, consumerText.size()));
    assert(normalized.at("documents").at(declaration).at("types")[0].at("id") == "declaration");
    auto publish = [&](Json input) {
        input["snapshot"] = client.session.snapshot;
        input["implementationNavigation"]["snapshot"] = client.session.snapshot;
        client.request("cx/updateFacts", {{"snapshot",client.session.snapshot},{"facts",cx::cxc_editor_facts(input)}});
    };
    const auto has = [&](const char* id) {
        const auto completion = client.request("textDocument/completion",
            cx::editor::test::at(target, consumerText, consumerText.size()));
        for (const auto& candidate : completion.at("items"))
            if (candidate.contains("data") && candidate["data"].contains("identity") &&
                candidate["data"]["identity"]["id"] == id) return true;
        return false;
    };
    publish(multi);
    assert(has("declared-supply"));
    multi["workspaceCompletions"][0]["textDocument"]["uri"] = declaration;
    publish(multi);
    assert(!has("declared-supply"));
}
