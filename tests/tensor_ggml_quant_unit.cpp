#include "tensor_test.hpp"
#include "tensor_gguf_fixture.hpp"
#include <cx/tensor/ggml_quant.hpp>
#include <cx/tensor/gguf.hpp>
#include <limits>
#include <cx/tensor/matmul.hpp>
using namespace cx::tensor;
int main(){std::vector<std::uint8_t> q4(18,0x98);q4[0]=0;q4[1]=0x3c;auto four=dequantize_q4_0({32},q4);REQUIRE(four);REQUIRE(tensor_test::at(four->view(),{0})==0);REQUIRE(tensor_test::at(four->view(),{16})==1);
    std::vector<std::uint8_t> q8(34);q8[0]=0;q8[1]=0x38;q8[2]=127;q8[3]=128;q8[4]=255;auto eight=dequantize_q8_0({32},q8);REQUIRE(eight);REQUIRE(tensor_test::at(eight->view(),{0})==63.5f);REQUIRE(tensor_test::at(eight->view(),{1})==-64);REQUIRE(tensor_test::at(eight->view(),{2})==-0.5f);
    auto row=Tensor::allocate(DType::f32,{1,32});REQUIRE(row);for(std::size_t i=0;i<16;++i)REQUIRE(write_f32(row->view(),Shape{0,i},static_cast<float>(i)-8));auto encoded=quantize_q4_0(row->view());REQUIRE(encoded);REQUIRE(encoded->bytes.size()==18);REQUIRE(encoded->bytes[0]==0);REQUIRE(encoded->bytes[1]==0x3c);REQUIRE(encoded->bytes[2]==0x80);REQUIRE(encoded->bytes[17]==0x8f);
    auto q8row=Tensor::allocate(DType::f32,{32});REQUIRE(q8row);REQUIRE(write_f32(q8row->view(),Shape{0},127));REQUIRE(write_f32(q8row->view(),Shape{1},-127));auto encoded8=quantize_q8_0(q8row->view());REQUIRE(encoded8);REQUIRE(encoded8->bytes[0]==0);REQUIRE(encoded8->bytes[1]==0x3c);REQUIRE(encoded8->bytes[2]==127);REQUIRE(encoded8->bytes[3]==129);
    // The emitted row bytes can be consumed as a real GGUF tensor payload.
    tensor_test::GgufFixture image;image.header(1,0);image.directory("weight",2,{32});image.pad(32);for(auto byte:encoded->bytes)image.bytes.push_back(static_cast<std::byte>(byte));auto directory=gguf::read(image.bytes);REQUIRE(directory);auto loaded=gguf::load_tensor(*directory,image.bytes,"weight");REQUIRE(loaded);REQUIRE(tensor_test::at(loaded->view(),{0})==-8);REQUIRE(tensor_test::at(loaded->view(),{15})==7);
    auto bad=tensor_test::make({1},{1});REQUIRE(!quantize_q4_0(bad.view()));REQUIRE(!dequantize_q8_0({32},std::span<const std::uint8_t>(q8).first(33)));REQUIRE(!quantize_q8_0(q8row->view(),1));auto nan=tensor_test::make({32},{0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,std::numeric_limits<float>::quiet_NaN()});REQUIRE(!quantize_q4_0(nan.view()));
    auto empty=Tensor::allocate(DType::f32,{0,32});REQUIRE(empty);auto no_rows=quantize_q4_0(empty->view());REQUIRE(no_rows);REQUIRE(no_rows->bytes.empty());REQUIRE(dequantize_q4_0({0,32},no_rows->bytes));

    // Real wire encoder -> GGUF page bytes -> native loader -> matrix consumer.
    auto backing=Tensor::zeros(DType::f32,{2,64}); REQUIRE(backing);
    for(std::size_t r=0;r<2;++r)for(std::size_t j=0;j<32;++j)
        REQUIRE(write_f32(backing->view(),Shape{r,2*j+1},r==0?1.0f:-2.0f));
    auto layout=slice(backing->layout(),1,1,64,2); REQUIRE(layout);
    TensorView borrowed{*layout,backing->view().storage};
    for(bool q4:{true,false}) {
        const std::size_t width=q4?18:34;
        auto packed=q4?quantize_q4_0(borrowed,2*width):quantize_q8_0(borrowed,2*width);
        REQUIRE(packed && packed->bytes.size()==2*width);
        auto direct=q4?dequantize_q4_0({2,32},packed->bytes,256):dequantize_q8_0({2,32},packed->bytes,256);
        REQUIRE(direct);
        tensor_test::GgufFixture wire;wire.header(1,0);wire.directory("weight",q4?2:8,{32,2});wire.pad(32);
        for(auto byte:packed->bytes)wire.bytes.push_back(static_cast<std::byte>(byte));
        auto metadata=gguf::read(wire.bytes);REQUIRE(metadata);
        auto imported=gguf::load_tensor(*metadata,wire.bytes,"weight",256);REQUIRE(imported);
        REQUIRE(!gguf::load_tensor(*metadata,wire.bytes,"weight",255));
        for(std::size_t r=0;r<2;++r)for(std::size_t j=0;j<32;++j)
            REQUIRE(tensor_test::at(imported->view(),{r,j})==tensor_test::at(direct->view(),{r,j}));
        // Mutate scale of second block after successful owning load.
        const auto offset=metadata->data_offset+width;
        for(auto scale:{std::uint16_t{0x7c00},std::uint16_t{0xfc00},std::uint16_t{0x7e00}}) {
            wire.bytes[offset]=static_cast<std::byte>(scale&255);
            wire.bytes[offset+1]=static_cast<std::byte>(scale>>8);
            packed->bytes[width]=static_cast<std::uint8_t>(scale&255);
            packed->bytes[width+1]=static_cast<std::uint8_t>(scale>>8);
            auto bad_file=gguf::load_tensor(*metadata,wire.bytes,"weight");
            auto bad_direct=q4?dequantize_q4_0({2,32},packed->bytes):dequantize_q8_0({2,32},packed->bytes);
            REQUIRE(!bad_file && bad_file.error().code==ErrorCode::invalid_data);
            REQUIRE(!bad_direct && bad_direct.error().code==ErrorCode::invalid_data);
        }
        wire.bytes.clear();
        auto weights=transpose(imported->layout(),Shape{1,0});REQUIRE(weights);
        auto activations=Tensor::zeros(DType::f32,{1,32});REQUIRE(activations);
        for(std::size_t j=0;j<32;++j)REQUIRE(write_f32(activations->view(),Shape{0,j},1));
        auto product=matmul(activations->view(),TensorView{*weights,imported->view().storage});REQUIRE(product);
        REQUIRE(tensor_test::at(product->view(),{0,0})==32*tensor_test::at(direct->view(),{0,0}));
        REQUIRE(tensor_test::at(product->view(),{0,1})==32*tensor_test::at(direct->view(),{1,0}));
    }
}
