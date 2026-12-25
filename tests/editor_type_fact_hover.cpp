// SPDX-License-Identifier: Apache-2.0
#include "editor_type_fact_hover.hpp"

#include <cassert>

using cx::Json;
using cx::editor::type_fact_hover;

int main() {
    const Json facts = {
        {"format", "cx-editor-facts/1"},
        {"documents", {{"file:///work/main.cx", {
            {"types", Json::array({
                Json{{"range", {{"start", {{"line", 2}, {"character", 4}}}, {"end", {{"line", 2}, {"character", 4}}}}},
                    {"declared", {{"kind", "cx.native-type/1"}, {"spelling", "Widget*"}}},
                    {"computed", {{"kind", "cx.native-type/1"}, {"spelling", "Widget const*"}}},
                    {"ownership", {{"ownership", "borrowed"}}},
                    {"cx", {{"sourceLocation", "src/widget.cx:12:5"}, {"moduleOrigin", "widgets.core"}}}}
            })}
        }}}}
    };

    const auto hover = type_fact_hover(facts, "file:///work/main.cx", {{"line", 2}, {"character", 4}});
    assert(hover.is_object());
    assert(hover["contents"]["kind"] == "markdown");
    const auto markdown = hover["contents"]["value"].get<std::string>();
    assert(markdown.find("Declared type: Widget\\*") == std::string::npos);
    assert(markdown.find("Widget\\*") != std::string::npos);
    assert(markdown.find("Widget const\\*") != std::string::npos);
    assert(markdown.find("borrowed") != std::string::npos);
    assert(markdown.find("src/widget\\.cx:12:5") != std::string::npos);
    assert(markdown.find("widgets\\.core") != std::string::npos);

    auto repeated = facts;
    auto& rows = repeated["documents"]["file:///work/main.cx"]["types"];
    auto same = rows[0];
    same["declared"]["spelling"] = "Widget*";
    same["computed"]["spelling"] = "Widget*";
    same["cx"]["module"] = "widgets.core";
    auto other = same;
    other["cx"]["moduleOrigin"] = "widgets.extra";
    other["cx"]["module"] = "widgets.extra";
    rows = Json::array({same,same,other});
    const auto compact = type_fact_hover(repeated,"file:///work/main.cx",{{"line",2},{"character",4}});
    assert(compact.at("range") == same.at("range"));
    assert(compact.at("contents").at("value") ==
        "**Declared type:** Widget\\*\n\n**Inferred type:** Widget\\*\n\n**Ownership:** borrowed"
        "\n\n**Source:** src/widget\\.cx:12:5\n\n**Module:** widgets\\.core\n\n**Module:** widgets\\.extra");

    assert(type_fact_hover(facts, "file:///work/main.cx", {{"line", 2}, {"character", 5}}).is_null());
    assert(type_fact_hover(facts, "file:///work/other.cx", {{"line", 2}, {"character", 4}}).is_null());

    const Json hostile = {{"documents", {{"file:///work/hostile.cx", {
        {"types", Json::array({Json{
            {"range", {{"start", {{"line", 0}, {"character", 0}}}, {"end", {{"line", 0}, {"character", 0}}}}},
            {"computed", {{"spelling", "`[not trusted](url)*"}}}
        }})}
    }}}}};
    const auto escaped = type_fact_hover(hostile, "file:///work/hostile.cx", {{"line", 0}, {"character", 0}});
    assert(escaped["contents"]["value"] == "**Inferred type:** \\`\\[not trusted\\]\\(url\\)\\*");

    auto nested = facts;
    auto& observations = nested["documents"]["file:///work/main.cx"]["types"];
    auto outer = observations[0];
    outer["range"] = {{"start", {{"line", 2}, {"character", 0}}}, {"end", {{"line", 2}, {"character", 9}}}};
    auto inner = observations[0];
    inner["declared"]["spelling"] = "int";
    observations = Json::array({outer, inner});
    const auto narrow = type_fact_hover(nested, "file:///work/main.cx", {{"line", 2}, {"character", 4}});
    assert(narrow["range"] == inner["range"]);
    assert(narrow["contents"]["value"].get<std::string>().find("Widget\\*") != std::string::npos);
    assert(narrow["contents"]["value"].get<std::string>().find("**Declared type:** int") != std::string::npos);
    observations = Json::array({inner, outer});
    assert(type_fact_hover(nested,"file:///work/main.cx",{{"line",2},{"character",4}})["range"] == inner["range"]);

    // Exercise actual normalizer, not only already-normalized test rows.
    const cx::string uri="file:///work/main.cx";
    Json report=facts;report["provider"]="fixture";
    auto& rows2=report["documents"][uri]["types"];
    rows2[0]["cx"]["ownership"]="borrowed";
    const auto normalized=cx::editor::normalize_facts(report);
    Json caps={{"textDocument",{{"hover",{{"contentFormat",Json::array({"plaintext","markdown"})}}}}}};
    const Json at={{"line",2},{"character",4}};
    auto plain=type_fact_hover(normalized,uri,at,caps);
    assert(plain["contents"]["kind"]=="plaintext");
    assert(plain["contents"]["value"]=="Declared type: Widget*\n\nInferred type: Widget const*\n\nOwnership: borrowed\n\nSource: src/widget.cx:12:5\n\nModule: widgets.core");
    auto& formats=caps["textDocument"]["hover"]["contentFormat"];
    formats=Json::array({"unknown","markdown","plaintext"});
    auto preferred=type_fact_hover(normalized,uri,at,caps);
    assert(preferred["contents"]["kind"]=="markdown");
    assert(preferred["contents"]["value"]==markdown);
    assert(preferred["range"]==plain["range"]);
    formats=Json::array({"unknown","plaintext"});
    assert(type_fact_hover(normalized,uri,at,caps)==plain);
    formats="plaintext";
    assert(type_fact_hover(normalized,uri,at,caps)==preferred);
}
