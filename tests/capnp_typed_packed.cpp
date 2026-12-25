// SPDX-License-Identifier: Apache-2.0
#include <cx/model.hpp>
#include <cx/model/capnp_model_aliases.hpp>
#include <algorithm>
#include <cassert>
#include <iostream>
#include <optional>

namespace schema=cx::model::capnp::schema;
namespace wire=cx::model::capnp::impl;
namespace dynamic=cx::model::capnp::dynamic;
struct Sample {
    std::uint32_t count=1;
    std::optional<std::string> note;
    std::vector<std::uint16_t> values;
    static constexpr auto cx_fields() {
        return std::tuple{cx::model::field<&Sample::count>("count").range(1,100),
            cx::model::field<&Sample::note>("note"),
            cx::model::field<&Sample::values>("values")};
    }
};

int main() {
    auto binding=schema::bind_model_fields<Sample>({"Sample",0xabcdef1234567890ULL},
        schema::field_options<&Sample::count>(0),schema::field_options<&Sample::note>(1),
        schema::field_options<&Sample::values>(2));
    assert(binding);
    const Sample sample{7,std::string("hello"),{0,42,0}};
    auto packed=schema::encode_packed_typed_model(sample,*binding);
    assert(packed && !packed->bytes().empty());
    auto result=schema::decode_packed_typed_model<Sample>(packed->bytes(),*binding);
    assert(result && result->count==sample.count && result->note==sample.note &&
           result->values==sample.values);
    // Observe the actual expanded transport and ordinary typed data independently.
    auto expanded=wire::unpack(packed->bytes());
    assert(expanded);
    auto ordinary=schema::encode_typed_model(sample,*binding);
    assert(ordinary && std::ranges::equal(ordinary->bytes(),expanded->bytes()));
    auto direct=schema::decode_typed_model<Sample>(expanded->bytes(),*binding);
    assert(direct && direct->count==7 && direct->values.size()==3);
    auto invalid=schema::encode_packed_typed_model(Sample{101,{},{}},*binding);
    assert(!invalid && std::holds_alternative<cx::model::validation_error>(invalid.error()));
    const auto& issues=std::get<cx::model::validation_error>(invalid.error()).errors;
    assert(issues.size()==1 && std::get<std::string>(issues.front().loc.front())=="count");
    auto raw=cx::json::parse(R"({"count":0,"note":null,"values":[]})");
    assert(raw);
    auto encoded=schema::encode_model_with_aliases(*raw,*binding);
    assert(encoded);
    auto packed_invalid_value=wire::pack(encoded->bytes());
    assert(packed_invalid_value);
    auto rejected=schema::decode_packed_typed_model<Sample>(packed_invalid_value->bytes(),*binding);
    assert(!rejected && std::holds_alternative<cx::model::validation_error>(rejected.error()));
    const auto& decode_issues=std::get<cx::model::validation_error>(rejected.error()).errors;
    assert(decode_issues.size()==1);
    std::cout << "PASS Capnp explicit packed typed transport and validation\n"
              << "Observed packed_bytes=" << packed->bytes().size()
              << " expanded_bytes=" << expanded->bytes().size()
              << " equal_frame=1 sample_items=" << direct->values.size()
              << " encode_validation_errors=" << issues.size()
              << " decode_validation_errors=" << decode_issues.size() << '\n';
}
