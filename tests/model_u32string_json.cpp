// SPDX-License-Identifier: Apache-2.0
#include <cx/model.hpp>
#include <cassert>
#include <iostream>
#include <string>
#include <vector>
using namespace cx::model;
struct Label {
    std::u32string text;
    static constexpr auto cx_fields() { return fields(field<&Label::text>("text").length(2,2)); }
};
int main() {
    std::string bytes = R"({"text":"\u00e9\ud83d\ude03"})";
    auto label = validate_json<Label>(bytes);
    assert(label && label->text == U"é😃" && label->text.size() == 2);
    bytes.assign(bytes.size(), 'x');
    assert(label->text == U"é😃");
    auto output = dump_json(*label);
    assert(output && validate_json<Label>(*output).value().text == label->text);
    auto short_ = validate_json<Label>(R"({"text":"\ud83d\ude03"})");
    assert(!short_ && short_.error().errors[0].type == "string_too_short");
    label->text += U"x";
    auto long_ = dump_json(*label);
    assert(!long_ && long_.error().errors[0].type == "string_too_long");
    std::u32string extremes{char32_t{0}, char32_t{0x10ffff}};
    auto wire = dump_json(extremes);
    assert(wire && validate_json<std::u32string>(*wire).value() == extremes);
    std::u32string invalid = U"é";
    invalid.push_back(char32_t{0xd800});
    auto surrogate = dump_json(std::vector<std::u32string>{U"valid", invalid});
    assert(!surrogate && surrogate.error().errors[0].type == "string_unicode");
    assert(surrogate.error().errors[0].offset == 1);
    assert(surrogate.error().errors[0].loc == location({std::size_t(1)}));
    auto out_of_range = dump_json(std::u32string{char32_t{0x110000}});
    assert(!out_of_range && out_of_range.error().errors[0].offset == 0);
    auto schema_ = schema_json<Label>();
    assert(schema_.find("\"minLength\":2") != std::string::npos);
    assert(schema_.find("\"maxLength\":2") != std::string::npos);
    auto previous = validate_json<std::u16string>(R"("\u00e9\ud83d\ude03")");
    assert(previous && *previous == u"é😃");
    std::cout << "PASS u32string typed JSON scalar transcoding and Unicode range diagnostics\n";
}
