// SPDX-License-Identifier: Apache-2.0
#include <cx/model.hpp>
#include <cassert>
#include <iostream>
#include <string>
#include <vector>
using namespace cx::model;
struct TextRecord {
    std::u8string label;
    static constexpr auto cx_fields() { return fields(field<&TextRecord::label>("label").length(2,3)); }
};
static void native_nested_ownership_trace() {
    // Destroy original mutable source before observing decoded nested owners.
    auto decoded = [] {
        std::string transient = R"([{"label":"\u00e9\ud83d\ude03"},{"label":"A\u0000B"}])";
        return validate_json<std::vector<TextRecord>>(transient);
    }();
    assert(decoded && decoded->size()==2);
    assert((*decoded)[0].label == u8"é😃");
    assert((*decoded)[1].label.size()==3 && (*decoded)[1].label[1]==0);
    auto copied=*decoded;
    (*decoded)[0].label.assign(u8"xy");
    (*decoded)[1].label.clear();
    assert(copied[0].label==u8"é😃" && copied[1].label.size()==3 && copied[1].label[1]==0);
    auto encoded=dump_json(copied);
    assert(encoded);
    auto parsed=validate_json<std::vector<TextRecord>>(*encoded);
    assert(parsed && (*parsed)[0].label==copied[0].label && (*parsed)[1].label==copied[1].label);
    auto failures=[] {
        std::string raw=R"([{"label":false},{"label":"x"}])";
        return validate_json<std::vector<TextRecord>>(raw);
    }();
    assert(!failures && failures.error().errors.size()==2);
    const auto& a=failures.error().errors[0];
    const auto& b=failures.error().errors[1];
    assert(a.type=="string_type" && a.loc==location({std::size_t(0),std::string("label")}));
    assert(b.type=="string_too_short" && b.loc==location({std::size_t(1),std::string("label")}));
    copied[1].label=u8"é";
    copied[1].label.push_back(char8_t{0xff});
    auto invalid=dump_json(copied);
    assert(!invalid && invalid.error().errors.size()==1);
    const auto& bad=invalid.error().errors[0];
    assert(bad.type=="string_unicode" && bad.offset==2 &&
           bad.loc==location({std::size_t(1),std::string("label")}));
    std::cout << "TRACE model_owned_nested records=" << parsed->size()
              << " utf8_bytes=" << (*parsed)[0].label.size()
              << " embedded_nul_bytes=" << (*parsed)[1].label.size()
              << " retained_errors=" << failures.error().errors.size()
              << " invalid_offset=" << *bad.offset << " nested_index=1 field=label\n";
}
int main() {
    std::string input = R"({"label":"\u00e9\ud83d\ude03"})";
    auto model = validate_json<TextRecord>(input);
    assert(model && model->label == u8"é😃");
    input.assign(input.size(), 'x');
    assert(model->label == u8"é😃");
    auto output = dump_json(*model);
    assert(output);
    auto roundtrip = validate_json<TextRecord>(*output);
    assert(roundtrip && roundtrip->label == model->label);
    auto short_ = validate_json<TextRecord>(R"({"label":"\ud83d\ude03"})");
    assert(!short_ && short_.error().errors[0].type == "string_too_short");
    model->label = u8"é😃ab";
    auto long_ = dump_json(*model);
    assert(!long_ && long_.error().errors[0].type == "string_too_long");
    auto incompatible = validate_json<std::u8string>("false");
    assert(!incompatible && incompatible.error().errors[0].type == "string_type");
    std::u8string malformed = u8"é";
    malformed.push_back(char8_t{0xff});
    auto invalid = dump_json(std::vector<std::u8string>{u8"ok", malformed});
    assert(!invalid && invalid.error().errors[0].type == "string_unicode");
    assert(invalid.error().errors[0].offset == 2);
    assert(invalid.error().errors[0].loc == location({std::size_t(1)}));
    auto nul = validate_json<std::u8string>(R"("a\u0000b")");
    assert(nul && nul->size() == 3 && (*nul)[1] == 0);
    auto round_nul = dump_json(*nul);
    assert(round_nul && validate_json<std::u8string>(*round_nul).value() == *nul);
    auto schema_ = schema_json<TextRecord>();
    assert(schema_.find("\"minLength\":2") != std::string::npos);
    assert(schema_.find("\"maxLength\":3") != std::string::npos);
    native_nested_ownership_trace();
    std::cout << "PASS u8string typed JSON owning UTF-8, scalar lengths, schema and invalid offsets\n";
}
