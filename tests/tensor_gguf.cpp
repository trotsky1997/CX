#include "tensor_gguf_fixture.hpp"
#include <cx/tensor/gguf.hpp>
#include <cx/tensor/half.hpp>
#include <bit>
#include <cstring>
using namespace cx::tensor;
int main(){tensor_test::GgufFixture fixture;fixture.header(1,5);fixture.alignment(24);
    fixture.text("general.name");fixture.word(8,4);fixture.text("owned model");fixture.text("sample.negative");fixture.word(5,4);fixture.word(0xfffffffe,4);
    fixture.text("sample.float");fixture.word(6,4);fixture.word(std::bit_cast<std::uint32_t>(1.5f),4);
    fixture.text("sample.nested");fixture.word(9,4);fixture.word(9,4);fixture.word(1,8);fixture.word(2,4);fixture.word(2,8);fixture.word(11,2);fixture.word(12,2);
    fixture.directory("weight",0,{3,2});fixture.pad(24);for(float value:{1,2,3,4,5,6})fixture.word(std::bit_cast<std::uint32_t>(value),4);
    auto document=gguf::read(fixture.bytes);REQUIRE(document);REQUIRE(document->alignment==24);REQUIRE(document->tensors[0].dimensions==std::vector<std::uint64_t>({3,2}));
    REQUIRE(std::get<std::int32_t>(document->metadata[2].value)==-2);REQUIRE(std::get<float>(document->metadata[3].value)==1.5f);auto array=std::get<gguf::Array>(document->metadata[4].value);REQUIRE(array.element_type==9);REQUIRE(array.count==1);REQUIRE(array.bytes.size()==16);
    auto tensor=gguf::load_tensor(*document,fixture.bytes,"weight");REQUIRE(tensor);REQUIRE(tensor->shape()==Shape({2,3}));REQUIRE(tensor_test::at(tensor->view(),{1,2})==6);fixture.bytes.clear();REQUIRE(std::get<std::string>(document->metadata[1].value)=="owned model");REQUIRE(tensor_test::at(tensor->view(),{1,0})==4);
    for(std::uint32_t type:{2u,3u,6u,7u,8u,9u}){tensor_test::GgufFixture compressed;compressed.header(1,0);compressed.directory("q",type,{32});compressed.pad(32);compressed.word(0x3c00,2);
        if(type==3||type==7)compressed.word(0x4000,2);if(type==9)compressed.word(0,2);
        if(type==6||type==7)compressed.word(0xffffffffu,4);
        if(type==8||type==9){for(unsigned i=0;i<32;++i)compressed.word(i==0?255:1,1);}else{for(unsigned i=0;i<16;++i)compressed.word(type==2?0x98:type==3?0x21:type==6?0x01:0x21,1);}
        auto info=gguf::read(compressed.bytes);REQUIRE(info);auto values=gguf::load_tensor(*info,compressed.bytes,"q");REQUIRE(values);REQUIRE(values->dtype()==DType::f32);
        if(type==2){REQUIRE(tensor_test::at(values->view(),{0})==0);REQUIRE(tensor_test::at(values->view(),{16})==1);}if(type==3){REQUIRE(tensor_test::at(values->view(),{0})==3);REQUIRE(tensor_test::at(values->view(),{16})==4);}if(type==6){REQUIRE(tensor_test::at(values->view(),{0})==1);REQUIRE(tensor_test::at(values->view(),{16})==0);}if(type==7){REQUIRE(tensor_test::at(values->view(),{0})==19);REQUIRE(tensor_test::at(values->view(),{16})==20);}if(type==8||type==9)REQUIRE(tensor_test::at(values->view(),{0})==-1);
        compressed.bytes.pop_back();REQUIRE(!gguf::read(compressed.bytes));}
    tensor_test::GgufFixture invalid;invalid.header(0,1);invalid.text("sample.boolean");invalid.word(7,4);invalid.word(2,1);invalid.pad(32);REQUIRE(!gguf::read(invalid.bytes));
    tensor_test::GgufFixture unknown;unknown.header(1,0);unknown.directory("unknown",999,{1});unknown.pad(32);auto metadata=gguf::read(unknown.bytes);REQUIRE(metadata);REQUIRE(!gguf::load_tensor(*metadata,unknown.bytes,"unknown"));
    gguf::Limits limited;limited.max_metadata_entries=0;tensor_test::GgufFixture header;header.header(0,1);header.alignment(32);header.pad(32);REQUIRE(!gguf::read(header.bytes,limited));

    // Both individually in-range and aligned; the known payloads intersect.
    tensor_test::GgufFixture overlapping;overlapping.header(2,0);
    overlapping.directory("first",0,{10});
    overlapping.directory("second",0,{2});
    overlapping.bytes[overlapping.bytes.size()-8]=std::byte{32};
    overlapping.pad(32);
    for(unsigned i=0;i<10;++i)overlapping.word(std::bit_cast<std::uint32_t>(1.0f),4);
    auto overlap=gguf::read(overlapping.bytes);
    REQUIRE(!overlap && overlap.error().code==ErrorCode::invalid_data);
    REQUIRE(overlap.error().message=="GGUF tensor payloads overlap");
}
