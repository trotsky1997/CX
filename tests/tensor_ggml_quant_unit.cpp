#include "tensor_test.hpp"
#include "tensor_gguf_fixture.hpp"
#include <cx/tensor/ggml_quant.hpp>
#include <cx/tensor/gguf.hpp>
#include <limits>
using namespace cx::tensor;
int main(){std::vector<std::uint8_t> q4(18,0x98);q4[0]=0;q4[1]=0x3c;auto four=dequantize_q4_0({32},q4);REQUIRE(four);REQUIRE(tensor_test::at(four->view(),{0})==0);REQUIRE(tensor_test::at(four->view(),{16})==1);
    std::vector<std::uint8_t> q8(34);q8[0]=0;q8[1]=0x38;q8[2]=127;q8[3]=128;q8[4]=255;auto eight=dequantize_q8_0({32},q8);REQUIRE(eight);REQUIRE(tensor_test::at(eight->view(),{0})==63.5f);REQUIRE(tensor_test::at(eight->view(),{1})==-64);REQUIRE(tensor_test::at(eight->view(),{2})==-0.5f);
    auto row=Tensor::allocate(DType::f32,{1,32});REQUIRE(row);for(std::size_t i=0;i<16;++i)REQUIRE(write_f32(row->view(),Shape{0,i},static_cast<float>(i)-8));auto encoded=quantize_q4_0(row->view());REQUIRE(encoded);REQUIRE(encoded->bytes.size()==18);REQUIRE(encoded->bytes[0]==0);REQUIRE(encoded->bytes[1]==0x3c);REQUIRE(encoded->bytes[2]==0x80);REQUIRE(encoded->bytes[17]==0x8f);
    auto q8row=Tensor::allocate(DType::f32,{32});REQUIRE(q8row);REQUIRE(write_f32(q8row->view(),Shape{0},127));REQUIRE(write_f32(q8row->view(),Shape{1},-127));auto encoded8=quantize_q8_0(q8row->view());REQUIRE(encoded8);REQUIRE(encoded8->bytes[0]==0);REQUIRE(encoded8->bytes[1]==0x3c);REQUIRE(encoded8->bytes[2]==127);REQUIRE(encoded8->bytes[3]==129);
    // The emitted row bytes can be consumed as a real GGUF tensor payload.
    tensor_test::GgufFixture image;image.header(1,0);image.directory("weight",2,{32});image.pad(32);for(auto byte:encoded->bytes)image.bytes.push_back(static_cast<std::byte>(byte));auto directory=gguf::read(image.bytes);REQUIRE(directory);auto loaded=gguf::load_tensor(*directory,image.bytes,"weight");REQUIRE(loaded);REQUIRE(tensor_test::at(loaded->view(),{0})==-8);REQUIRE(tensor_test::at(loaded->view(),{15})==7);
    auto bad=tensor_test::make({1},{1});REQUIRE(!quantize_q4_0(bad.view()));REQUIRE(!dequantize_q8_0({32},std::span<const std::uint8_t>(q8).first(33)));REQUIRE(!quantize_q8_0(q8row->view(),1));auto nan=tensor_test::make({32},{0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,std::numeric_limits<float>::quiet_NaN()});REQUIRE(!quantize_q4_0(nan.view()));
    auto empty=Tensor::allocate(DType::f32,{0,32});REQUIRE(empty);auto no_rows=quantize_q4_0(empty->view());REQUIRE(no_rows);REQUIRE(no_rows->bytes.empty());REQUIRE(dequantize_q4_0({0,32},no_rows->bytes));
}
