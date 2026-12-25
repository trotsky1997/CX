// SPDX-License-Identifier: Apache-2.0
#include <cx/model.hpp>
#include <cassert>
#include <iostream>
#include <string>
#include <vector>
using namespace cx::model;
struct Wide {
    std::wstring label;
    static constexpr auto cx_fields() { return fields(field<&Wide::label>("label").length(2,2)); }
};
int main() {
    auto model = validate_json<Wide>(R"({"label":"\u00e9\ud83d\ude03"})");
    assert(model && model->label == L"é😃");
    assert(model->label.size() == (sizeof(wchar_t)==2 ? 3 : 2));
    auto wire = dump_json(*model);
    assert(wire && validate_json<Wide>(*wire).value().label == model->label);
    model->label += L"x";
    auto long_ = dump_json(*model);
    assert(!long_ && long_.error().errors[0].type == "string_too_long");
    auto nul = validate_json<std::wstring>(R"("a\u0000b")");
    assert(nul && nul->size() == 3 && (*nul)[1] == 0);
    assert(validate_json<std::wstring>(dump_json(*nul).value()).value() == *nul);
    std::wstring bad = L"é";
    bad.push_back(static_cast<wchar_t>(0xd800));
    auto invalid = dump_json(std::vector<std::wstring>{L"ok", bad});
    assert(!invalid && invalid.error().errors[0].type == "string_unicode");
    assert(invalid.error().errors[0].offset == 1);
    assert(invalid.error().errors[0].loc == location({std::size_t(1)}));
    if constexpr (sizeof(wchar_t) == 4) {
        auto outside = dump_json(std::wstring{static_cast<wchar_t>(0x110000)});
        assert(!outside && outside.error().errors[0].offset == 0);
    }
    auto schema_ = schema_json<Wide>();
    assert(schema_.find("\"minLength\":2") != std::string::npos);
    assert(schema_.find("\"maxLength\":2") != std::string::npos);
    std::cout << "PASS wstring typed JSON native wide scalar contract wchar_t bytes=" << sizeof(wchar_t) << '\n';
}
