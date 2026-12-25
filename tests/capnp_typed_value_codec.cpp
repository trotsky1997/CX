// SPDX-License-Identifier: Apache-2.0
#include <cx/model.hpp>
#include <cx/model/capnp_model_aliases.hpp>
#include <cassert>
#include <iostream>
#include <optional>
#include <vector>

namespace schema=cx::model::capnp::schema;
namespace dynamic=cx::model::capnp::dynamic;

struct Entry {
    std::uint32_t count=1;
    std::string title;
    std::optional<std::string> note;
    std::vector<std::uint16_t> samples;
    static constexpr auto cx_fields() {
        return std::tuple{cx::model::field<&Entry::count>("count").range(1,1000),
            cx::model::field<&Entry::title>("title"),cx::model::field<&Entry::note>("note"),
            cx::model::field<&Entry::samples>("samples")};
    }
};

int main() {
    constexpr std::uint64_t id=0xabcddcba12345678ULL;
    auto binding=schema::bind_model_fields<Entry>({"Entry",id},
        schema::field_model<&Entry::count>(0,schema::Type{"UInt8",{}}),
        schema::field_options<&Entry::title>(1),schema::field_options<&Entry::note>(2),
        schema::field_options<&Entry::samples>(3));
    assert(binding);
    std::size_t messages=0, wire_bytes=0, absent=0, present=0;
    for(const auto& original : {Entry{7,"first",std::nullopt,{1,2}},
                                Entry{8,"second",std::string("note"),{3}}}) {
        auto bytes=schema::encode_typed_model(original,*binding);
        assert(bytes && !bytes->bytes().empty());
        ++messages; wire_bytes+=bytes->bytes().size();
        auto decoded=schema::decode_typed_model<Entry>(bytes->bytes(),*binding);
        assert(decoded && decoded->count==original.count && decoded->title==original.title &&
               decoded->note==original.note && decoded->samples==original.samples);
        if(decoded->note) ++present; else ++absent;
    }
    auto model_error=schema::encode_typed_model(Entry{1001,"bad",{},{}},*binding);
    assert(!model_error && std::holds_alternative<cx::model::validation_error>(model_error.error()));
    const auto& errors=std::get<cx::model::validation_error>(model_error.error()).errors;
    assert(errors.size()==1 && errors[0].loc.size()==1 &&
           std::get<std::string>(errors[0].loc[0])=="count");
    auto wire_error=schema::encode_typed_model(Entry{300,"bad",{},{}},*binding);
    assert(!wire_error && std::holds_alternative<dynamic::Error>(wire_error.error()));
    const auto& native=std::get<dynamic::Error>(wire_error.error());
    assert(native.code==dynamic::ErrorCode::out_of_range && native.path=="$[\"count\"]");
    // This valid wire value intentionally violates the model rule, not the wire layout.
    auto raw=cx::json::parse(R"({"count":0,"title":"raw","note":null,"samples":[]})");
    assert(raw);
    auto input=schema::encode_model_with_aliases(*raw,*binding);
    assert(input);
    auto rejected=schema::decode_typed_model<Entry>(input->bytes(),*binding);
    assert(!rejected && std::holds_alternative<cx::model::validation_error>(rejected.error()));
    const auto& decoded_errors=std::get<cx::model::validation_error>(rejected.error()).errors;
    assert(decoded_errors.size()==1 && decoded_errors[0].loc.size()==1 &&
           std::get<std::string>(decoded_errors[0].loc[0])=="count");
    assert(messages==2 && wire_bytes>0 && absent==1 && present==1);
    std::cout << "PASS Capnp owning typed value native codec roundtrip and diagnostics\n"
              << "Observed typed_messages=" << messages << " wire_bytes=" << wire_bytes
              << " absent=" << absent << " present=" << present
              << " model_error_count=" << errors.size() << " wire_error_path=" << native.path
              << " decode_validation_errors=" << decoded_errors.size() << '\n';
}
