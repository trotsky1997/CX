// SPDX-License-Identifier: Apache-2.0
#include <cx/model.hpp>
#include <cx/model/capnp_model_aliases.hpp>
#include <cassert>
#include <iostream>

namespace schema=cx::model::capnp::schema;
namespace wire=cx::model::capnp::impl;

struct Texts {
    std::u8string utf8;
    std::u16string utf16;
    std::u32string utf32;
    std::wstring wide;
    static constexpr auto cx_fields() {
        return std::tuple{cx::model::field<&Texts::utf8>("utf8"),
            cx::model::field<&Texts::utf16>("utf16"),cx::model::field<&Texts::utf32>("utf32"),
            cx::model::field<&Texts::wide>("wide")};
    }
};

int main() {
    constexpr std::uint64_t id=0xabcddcba12345678ULL;
    auto binding=schema::bind_model_fields<Texts>({"Texts",id},
        schema::field_options<&Texts::utf8>(0),schema::field_options<&Texts::utf16>(1),
        schema::field_options<&Texts::utf32>(2),schema::field_options<&Texts::wide>(3));
    assert(binding);
    const auto& fields=binding->layout.structures.front().fields;
    assert(fields.size()==4);
    Texts original{u8"\u00e9\U0001f600",u"\u00e9\U0001f600",U"\u00e9\U0001f600",L"\u00e9\U0001f600"};
    auto bytes=schema::encode_typed_model(original,*binding);
    assert(bytes && !bytes->bytes().empty());
    auto decoded=schema::decode_typed_model<Texts>(bytes->bytes(),*binding);
    assert(decoded && decoded->utf8==original.utf8 && decoded->utf16==original.utf16 &&
           decoded->utf32==original.utf32 && decoded->wide==original.wide);
    const std::string expected="\xc3\xa9\xf0\x9f\x98\x80";
    auto reader=wire::Reader::parse(*bytes);
    assert(reader);
    auto root=reader->root().as_struct();
    assert(root);
    std::size_t text_fields=0,payload_bytes=0,terminators=0;
    for(const auto& field:fields) {
        assert(field.type.kind==schema::WireType::text);
        auto pointer=root->pointer(field.pointer_index);
        auto text=pointer.text();
        auto list=pointer.as_list();
        assert(text && *text==expected && list && list->element_size()==wire::ElementSize::byte);
        assert(list->size()==text->size()+1);
        auto tail=list->scalar<std::uint8_t>(list->size()-1);
        assert(tail && *tail==0);
        ++text_fields;payload_bytes+=text->size();++terminators;
    }
    auto bad=original;
    bad.utf16=std::u16string(1,static_cast<char16_t>(0xd800));
    auto rejected=schema::encode_typed_model(bad,*binding);
    assert(!rejected && std::holds_alternative<cx::model::validation_error>(rejected.error()));
    const auto& errors=std::get<cx::model::validation_error>(rejected.error()).errors;
    assert(errors.size()==1 && !errors[0].loc.empty() && std::get<std::string>(errors[0].loc[0])=="utf16");
    assert(text_fields==4 && payload_bytes==24 && terminators==4);
    std::cout << "PASS Capnp typed Unicode Text roundtrip and wire terminators\n"
              << "Observed wire_bytes=" << bytes->bytes().size() << " text_fields=" << text_fields
              << " payload_bytes=" << payload_bytes << " terminators=" << terminators
              << " invalid_unicode_errors=" << errors.size() << " wchar_bytes=" << sizeof(wchar_t) << '\n';
}
