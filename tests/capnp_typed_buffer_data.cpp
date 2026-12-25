// SPDX-License-Identifier: Apache-2.0
#include <cx/model.hpp>
#include <cx/model/capnp_model_aliases.hpp>
#include <array>
#include <cassert>
#include <iostream>

namespace schema=cx::model::capnp::schema;
namespace dynamic=cx::model::capnp::dynamic;

struct Packet {
    cx::Buffer payload;
    std::optional<cx::Buffer> extra;
    static constexpr auto cx_fields() {
        return std::tuple{cx::model::field<&Packet::payload>("payload").length(0,3),
                          cx::model::field<&Packet::extra>("extra")};
    }
};

int main() {
    constexpr std::uint64_t id=0xabcddcba12345678ULL;
    auto binding=schema::bind_model_fields<Packet>({"Packet",id},
        schema::field_options<&Packet::payload>(0),schema::field_options<&Packet::extra>(1));
    assert(binding && binding->layout.structures[0].fields[0].type.kind==schema::WireType::data);
    std::array<std::byte,3> octets{std::byte{0},std::byte{255},std::byte{128}};
    std::size_t messages=0,wire_bytes=0,payload_octets=0,optional_octets=0;
    for(bool present : {false,true}) {
        Packet packet;
        if(!present) packet.payload=cx::Buffer::copy(octets);
        else packet.extra=cx::Buffer::copy(octets);
        auto bytes=schema::encode_typed_model(packet,*binding);
        assert(bytes && !bytes->bytes().empty());
        ++messages;wire_bytes+=bytes->bytes().size();
        auto decoded=schema::decode_typed_model<Packet>(bytes->bytes(),*binding);
        assert(decoded && decoded->payload.size()==packet.payload.size() &&
               decoded->extra.has_value()==packet.extra.has_value());
        assert(std::equal(decoded->payload.bytes().begin(),decoded->payload.bytes().end(),packet.payload.bytes().begin()));
        payload_octets+=decoded->payload.size();
        if(decoded->extra) {
            assert(decoded->extra->size()==octets.size() &&
                   std::equal(decoded->extra->bytes().begin(),decoded->extra->bytes().end(),octets.begin()));
            optional_octets+=decoded->extra->size();
        }
    }
    auto invalid=cx::model::validate_json<Packet>(R"({"payload":[0,256],"extra":null})");
    assert(!invalid && invalid.error().errors.size()==1);
    const auto& error=invalid.error().errors.front();
    assert(error.loc.size()==2 && std::get<std::string>(error.loc[0])=="payload" &&
           std::get<std::size_t>(error.loc[1])==1);
    auto invalid_length=cx::json::parse(R"({"payload":[0,1,2,3],"extra":null})");
    assert(invalid_length);
    auto raw=schema::encode_model_with_aliases(*invalid_length,*binding);
    assert(raw); // Wire permits this, the typed descriptor length rule does not.
    auto rejected=schema::decode_typed_model<Packet>(raw->bytes(),*binding);
    assert(!rejected && std::holds_alternative<cx::model::validation_error>(rejected.error()));
    const auto& length_errors=std::get<cx::model::validation_error>(rejected.error()).errors;
    assert(length_errors.size()==1 && length_errors[0].loc.size()==1 &&
           std::get<std::string>(length_errors[0].loc[0])=="payload");
    assert(messages==2 && wire_bytes>0 && payload_octets==3 && optional_octets==3);
    std::cout << "PASS Capnp typed owning Buffer Data codec octets and optional state\n"
              << "Observed messages=" << messages << " wire_bytes=" << wire_bytes
              << " payload_octets=" << payload_octets << " optional_octets=" << optional_octets
              << " invalid_octet_index=1 length_errors=" << length_errors.size() << '\n';
}
