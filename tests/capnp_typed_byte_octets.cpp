// SPDX-License-Identifier: Apache-2.0
#include <cx/model.hpp>
#include <cx/model/capnp_model_aliases.hpp>
#include <array>
#include <cassert>
#include <iostream>

namespace schema=cx::model::capnp::schema;
namespace wire=cx::model::capnp::impl;

struct Packet {
    std::byte tag{};
    std::vector<std::byte> items;
    std::array<std::byte,3> blob{};
    static constexpr auto cx_fields() {
        return std::tuple{cx::model::field<&Packet::tag>("tag"),
            cx::model::field<&Packet::items>("items"),cx::model::field<&Packet::blob>("blob")};
    }
};

int main() {
    constexpr std::uint64_t id=0xabcddcba12345678ULL;
    auto binding=schema::bind_model_fields<Packet>({"Packet",id},
        schema::field_options<&Packet::tag>(0),schema::field_options<&Packet::items>(1),
        schema::field_model<&Packet::blob>(2,schema::Type{"Data",{}}));
    assert(binding);
    const auto& fields=binding->layout.structures.front().fields;
    assert(fields[0].type.kind==schema::WireType::uint8 &&
           fields[1].type.kind==schema::WireType::list &&
           fields[1].type.arguments.front().kind==schema::WireType::uint8 &&
           fields[2].type.kind==schema::WireType::data);
    Packet original{std::byte{255},{std::byte{0},std::byte{128},std::byte{255}},
                                  {std::byte{255},std::byte{128},std::byte{0}}};
    auto bytes=schema::encode_typed_model(original,*binding);
    assert(bytes && !bytes->bytes().empty());
    auto decoded=schema::decode_typed_model<Packet>(bytes->bytes(),*binding);
    assert(decoded && decoded->tag==original.tag && decoded->items==original.items && decoded->blob==original.blob);
    // Independent runtime observation through the native wire reader.
    auto reader=wire::Reader::parse(*bytes);
    assert(reader && reader->consumed_bytes()==bytes->bytes().size());
    auto root=reader->root().as_struct();
    assert(root);
    auto tag=root->scalar<std::uint8_t>(fields[0].bit_offset);
    assert(tag && *tag==255);
    auto list=root->pointer(fields[1].pointer_index).as_list();
    auto blob=root->pointer(fields[2].pointer_index).as_list();
    assert(list && blob && list->element_size()==wire::ElementSize::byte &&
           blob->element_size()==wire::ElementSize::byte);
    assert(list->size()==3 && blob->size()==3);
    for(std::size_t i=0;i<3;++i) {
        auto item=list->scalar<std::uint8_t>(i);
        auto octet=blob->scalar<std::uint8_t>(i);
        assert(item && octet && *item==std::to_integer<std::uint8_t>(original.items[i]) &&
               *octet==std::to_integer<std::uint8_t>(original.blob[i]));
    }
    auto short_blob=cx::json::parse(R"({"tag":1,"items":[],"blob":[0,255]})");
    assert(short_blob);
    auto valid_wire=schema::encode_model_with_aliases(*short_blob,*binding);
    assert(valid_wire);
    auto invalid=schema::decode_typed_model<Packet>(valid_wire->bytes(),*binding);
    assert(!invalid && std::holds_alternative<cx::model::validation_error>(invalid.error()));
    const auto& errors=std::get<cx::model::validation_error>(invalid.error()).errors;
    assert(errors.size()==1 && errors[0].type=="array_size" && errors[0].loc.size()==1 &&
           std::get<std::string>(errors[0].loc[0])=="blob");
    std::cout << "PASS Capnp typed octet scalar/List/Data encoding and fixed array policy\n"
              << "Observed wire_bytes=" << bytes->bytes().size()
              << " byte_lists=2 list_items=" << list->size() << " data_items=" << blob->size()
              << " scalar_tag=" << unsigned(*tag) << " fixed_array_errors=" << errors.size() << '\n';
}
