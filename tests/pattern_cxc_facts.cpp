// SPDX-License-Identifier: Apache-2.0
#include "pattern_consumers.hpp"
#include "editor_protocol.hpp"
#include <cassert>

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
}
