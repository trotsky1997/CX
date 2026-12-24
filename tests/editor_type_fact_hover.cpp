// SPDX-License-Identifier: Apache-2.0
#include "editor_type_fact_hover.hpp"

#include <cassert>

using cx::editor::Json;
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
}
