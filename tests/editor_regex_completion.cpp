// SPDX-License-Identifier: Apache-2.0
// Source-only unit manifest for the repository's existing test harness.
#include "../src/editor_regex_completion.hpp"
#include "../src/editor_protocol.hpp"

#include <cassert>

namespace {
using cx::Json;
using cx::string;
using namespace cx::editor;

Json position(const string& text, std::size_t offset) {
    return offset_position(text, offset);
}

void pattern_object_keys_complete_as_toml() {
    const string source = "[files]\ninclude = { eng }\n";
    const auto at = source.find("eng") + 3;
    const auto items = regex_pattern_completions(source, position(source, at));
    assert(items.is_array());
    assert(items.size() == 1);
    assert(items[0]["label"] == "engine");
    assert(items[0]["textEdit"]["newText"] == "engine");
}

void pattern_key_location_is_the_key_range() {
    const string source = "[files]\ninclude = { regex = \"a+\" }\n";
    const auto at = source.find("regex") + 2;
    const auto loc = regex_pattern_location("file:///project/cx.toml", source,
                                            position(source, at));
    assert(loc.has_value());
    assert((*loc)["uri"] == "file:///project/cx.toml");
    assert((*loc)["range"]["start"] == position(source, source.find("regex")));
    assert((*loc)["range"]["end"] == position(source, source.find("regex") + 5));
}

void unrelated_toml_table_has_no_regex_completions() {
    const string source = "[package]\nsettings = { eng }\n";
    const auto at = source.find("eng") + 3;
    assert(regex_pattern_completions(source, position(source, at)).empty());
    assert(!regex_pattern_location("file:///project/cx.toml", source,
                                   position(source, at)).has_value());
    const string array = "settings = [{ regex = 'x', eng }]\n";
    assert(regex_pattern_completions(array, position(array, array.find("eng") + 3)).empty());
    assert(!regex_pattern_location("file:///project/cx.toml", array,
                                   position(array, array.find("regex") + 2)).has_value());
}

void literal_strings_do_not_change_table_boundaries() {
    const string source = "[files]\ninclude = { regex = 'a}#{{\\', max- }\n";
    const auto at = source.find("max-") + 4;
    const auto items = regex_pattern_completions(source, position(source, at));
    assert(items.size() == 1 && items[0]["label"] == "max-steps");
    const auto loc = regex_pattern_location("file:///project/cx.toml", source,
                                           position(source, source.find("regex") + 2));
    assert(loc && (*loc)["range"]["start"] == position(source, source.find("regex")));
    const string literal = "include = { regex = 'x\\', eng }";
    const auto after = regex_pattern_completions(literal, position(literal, literal.find("eng") + 3));
    assert(after.size() == 1 && after[0]["label"] == "engine");
    assert(regex_pattern_completions(source, position(source, source.find("#") + 1)).empty());
}

void pattern_objects_in_arrays_complete() {
    const string source = "sources = [{ regex = \"x\", max- }]";
    const auto at = source.find("max-") + 4;
    const auto items = regex_pattern_completions(source, position(source, at));
    assert(items.size() == 1 && items[0]["label"] == "max-steps");
    const string literal = "sources = ['# }', { regex = '{#', eng }]";
    const auto result = regex_pattern_completions(literal, position(literal, literal.find("eng") + 3));
    assert(result.size() == 1 && result[0]["label"] == "engine");
    assert(regex_pattern_location("file:///project/cx.toml", literal,
                                 position(literal, literal.find("regex") + 1)).has_value());
}

void basic_strings_comments_and_utf16_are_preserved() {
    const string source = "# { ignored }\ninclude = { regex = \"😀\\\"}#\", eng }";
    const auto at = source.find("eng") + 3;
    const auto items = regex_pattern_completions(source, position(source, at));
    assert(items.size() == 1 && items[0]["label"] == "engine");
    assert(items[0]["textEdit"]["range"]["start"] == position(source, source.find("eng")));
    const auto p = position(source, at);
    assert(position_offset(source, p) == at);
}

} // namespace

int main() {
    pattern_object_keys_complete_as_toml();
    pattern_key_location_is_the_key_range();
    unrelated_toml_table_has_no_regex_completions();
    literal_strings_do_not_change_table_boundaries();
    pattern_objects_in_arrays_complete();
    basic_strings_comments_and_utf16_are_preserved();
}
