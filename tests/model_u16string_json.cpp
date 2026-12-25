// SPDX-License-Identifier: Apache-2.0
#include <cx/model.hpp>
#include <cassert>
#include <iostream>
#include <string>
#include <vector>
using namespace cx::model;
struct Text {
    std::u16string label;
    static constexpr auto cx_fields() { return fields(field<&Text::label>("label").length(2,2)); }
};
int main() {
    std::string input = R"({"label":"\u00e9\ud83d\ude03"})";
    auto model = validate_json<Text>(input);
    assert(model && model->label == u"é😃" && model->label.size() == 3);
    input.assign(input.size(), 'x');
    auto wire = dump_json(*model);
    assert(wire && validate_json<Text>(*wire).value().label == model->label);
    assert(!validate_json<Text>(R"({"label":"\ud83d\ude03"})"));
    model->label += u"x";
    auto long_ = dump_json(*model);
    assert(!long_ && long_.error().errors[0].type == "string_too_long");
    auto nul = validate_json<std::u16string>(R"("a\u0000b")");
    assert(nul && nul->size() == 3 && (*nul)[1] == 0);
    assert(validate_json<std::u16string>(dump_json(*nul).value()).value() == *nul);
    std::u16string high = u"é";
    high.push_back(char16_t{0xd800});
    high.push_back(u'x');
    auto invalid = dump_json(std::vector<std::u16string>{u"ok", high});
    assert(!invalid && invalid.error().errors[0].type == "string_unicode");
    assert(invalid.error().errors[0].offset == 1);
    assert(invalid.error().errors[0].loc == location({std::size_t(1)}));
    auto low = dump_json(std::u16string{char16_t{0xdc00}});
    assert(!low && low.error().errors[0].offset == 0);
    auto trailing = dump_json(std::u16string{char16_t{0xd800}});
    assert(!trailing && trailing.error().errors[0].offset == 0);
    auto schema_ = schema_json<Text>();
    assert(schema_.find("\"minLength\":2") != std::string::npos);
    assert(schema_.find("\"maxLength\":2") != std::string::npos);
    std::cout << "PASS u16string typed JSON scalar transcoding, length and surrogate diagnostics\n";
}
