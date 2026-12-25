#include "tensor_test.hpp"
#include <cx/tensor/quantized_matmul.hpp>
#include <cx/tensor/matmul.hpp>
#include <limits>
using namespace cx::tensor;
int main(){auto a=tensor_test::make({1,2},{1,2});QuantizedTensor q8{{2,2},QuantizedFormat::q8_symmetric,{0.5f},std::vector<std::uint8_t>(32)};q8.bytes[0]=2;q8.bytes[1]=4;q8.bytes[2]=6;q8.bytes[3]=8;auto product=quantized_matmul(a.view(),q8);REQUIRE(product);REQUIRE(tensor_test::at(product->view(),{0,0})==7);REQUIRE(tensor_test::at(product->view(),{0,1})==10);q8.bytes[31]=1;REQUIRE(!quantized_matmul(a.view(),q8));
    QuantizedTensor q4{{2,2},QuantizedFormat::q4_symmetric,{1},std::vector<std::uint8_t>(16)};q4.bytes[0]=0x21;q4.bytes[1]=0x43;auto packed=quantized_matmul(a.view(),q4);REQUIRE(packed);REQUIRE(tensor_test::at(packed->view(),{0,1})==10);q4.bytes[0]=8;REQUIRE(!quantized_matmul(a.view(),q4));
    auto matrix=tensor_test::make({3,2},{1,2,3,4,5,6}),left=tensor_test::make({2,3},{1,2,3,4,5,6});auto quantized=quantize(matrix.view(),QuantizedFormat::q8_symmetric);REQUIRE(quantized);auto decoded=dequantize(*quantized);REQUIRE(decoded);auto expected=matmul(left.view(),decoded->view()),actual=quantized_matmul(left.view(),*quantized);REQUIRE(expected);REQUIRE(actual);REQUIRE(tensor_test::near(tensor_test::at(actual->view(),{1,1}),tensor_test::at(expected->view(),{1,1})));
    auto empty_left=Tensor::allocate(DType::f32,{3,0});REQUIRE(empty_left);QuantizedTensor empty{{0,2},QuantizedFormat::q8_symmetric,{},{}};auto zeros=quantized_matmul(empty_left->view(),empty);REQUIRE(zeros);REQUIRE(tensor_test::at(zeros->view(),{2,1})==0);

    // Actual direct packed kernel and independent decoded eager matmul parity.
    const float big=std::numeric_limits<float>::max();
    auto activation=tensor_test::make({1,3},{big,1,-big});
    auto weight=tensor_test::make({3,1},{1,1,1});
    for(auto format:{QuantizedFormat::q4_symmetric,QuantizedFormat::q8_symmetric}){
        auto compressed=quantize(weight.view(),format); REQUIRE(compressed);
        auto dequantized=dequantize(*compressed); REQUIRE(dequantized);
        auto direct=quantized_matmul(activation.view(),*compressed,4); REQUIRE(direct);
        auto decoded_eager=matmul(activation.view(),dequantized->view()); REQUIRE(decoded_eager);
        REQUIRE(tensor_test::at(direct->view(),{0,0})==1);
        REQUIRE(tensor_test::at(decoded_eager->view(),{0,0})==1);
        REQUIRE(!quantized_matmul(activation.view(),*compressed,3));
        auto native_max=tensor_test::make({1,1},{big});
        auto max_weight=quantize(native_max.view(),format); REQUIRE(max_weight);
        auto one=tensor_test::make({1,1},{1});
        auto result=quantized_matmul(one.view(),*max_weight); REQUIRE(result);
        REQUIRE(std::isfinite(tensor_test::at(result->view(),{0,0})));
        max_weight->bytes[0]=0;
        REQUIRE(tensor_test::at(result->view(),{0,0})>0);
    }
}
