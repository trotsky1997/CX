#include "tensor_test.hpp"
#include <cx/tensor/gguf.hpp>
#include <cx/tensor/gguf_write.hpp>
#include <cx/tensor/half.hpp>
#include <array>
#include <cstring>
using namespace cx::tensor;
int main(){auto input=tensor_test::make({2,3},{1,2,3,4,5,6});auto layout=transpose(input.layout(),std::array<std::size_t,2>{1,0});REQUIRE(layout);GgufWriteOptions options;options.alignment=24;options.string_metadata.push_back({"general.name","fixture"});
    auto image=write_gguf("cx",{{"weight",{*layout,input.view().storage}}},options);REQUIRE(image);auto parsed=gguf::read(image->bytes());REQUIRE(parsed);REQUIRE(parsed->version==3);REQUIRE(parsed->alignment==24);auto tensor=gguf::load_tensor(*parsed,image->bytes(),"weight");REQUIRE(tensor);REQUIRE(tensor->shape()==Shape({3,2}));REQUIRE(tensor_test::at(tensor->view(),{2,1})==6);image->clear();REQUIRE(tensor_test::at(tensor->view(),{0,1})==4);
    const std::array<std::int32_t,2> integers{-1,123456};auto i32=Tensor::from_bytes(DType::i32,{2},std::as_bytes(std::span(integers)));REQUIRE(i32);auto written=write_gguf("cx",{{"integer",i32->view()}});REQUIRE(written);auto info=gguf::read(written->bytes());REQUIRE(info);REQUIRE(info->tensors[0].type==26);auto loaded=gguf::load_tensor(*info,written->bytes(),"integer");REQUIRE(loaded);std::int32_t first;std::memcpy(&first,loaded->view().storage.data(),4);REQUIRE(first==-1);
    auto half=convert_float(input.view(),DType::f16);REQUIRE(half);auto half_image=write_gguf("cx",{{"half",half->view()}});REQUIRE(half_image);auto half_info=gguf::read(half_image->bytes());REQUIRE(half_info);auto half_tensor=gguf::load_tensor(*half_info,half_image->bytes(),"half");REQUIRE(half_tensor);REQUIRE(half_tensor->dtype()==DType::f16);auto restored=convert_float(half_tensor->view(),DType::f32);REQUIRE(restored);REQUIRE(tensor_test::at(restored->view(),{1,2})==6);
    REQUIRE(!write_gguf("Invalid",{{"a",input.view()}}));REQUIRE(!write_gguf("cx",{{"a",input.view()},{"a",input.view()}}));auto small=options;small.max_output_bytes=24;REQUIRE(!write_gguf("cx",{{"a",input.view()}},small));
    auto unsigned_values=Tensor::allocate(DType::u8,{1});REQUIRE(unsigned_values);REQUIRE(!write_gguf("cx",{{"u8",unsigned_values->view()}}));auto bad=options;bad.string_metadata.push_back({"general.alignment","bad"});REQUIRE(!write_gguf("cx",{{"a",input.view()}},bad));
    auto empty=write_gguf("cx",{});REQUIRE(empty);REQUIRE(gguf::read(empty->bytes()));
}
