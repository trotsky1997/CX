#include "tensor_test.hpp"
#include <cx/tensor/quantize.hpp>
#include <limits>
using namespace cx::tensor;
int main(){auto tensor=Tensor::allocate(DType::f32,{35});REQUIRE(tensor);for(std::size_t i=0;i<35;++i)REQUIRE(write_f32(tensor->view(),Shape{i},static_cast<float>(i)-17));
    for(auto format:{QuantizedFormat::q4_symmetric,QuantizedFormat::q8_symmetric}){auto packed=quantize(tensor->view(),format);REQUIRE(packed);REQUIRE(packed->scales.size()==2);REQUIRE(packed->bytes.size()==(format==QuantizedFormat::q4_symmetric?32:64));auto restored=dequantize(*packed);REQUIRE(restored);for(std::size_t i=0;i<35;++i){const auto expected=static_cast<float>(i)-17;const auto actual=tensor_test::at(restored->view(),{i});REQUIRE(std::abs(actual-expected)<=packed->scales[i/32]/2+1e-5f);}packed->bytes.pop_back();REQUIRE(!dequantize(*packed));}
    auto zero=Tensor::zeros(DType::f32,{33});REQUIRE(zero);auto compressed=quantize(zero->view(),QuantizedFormat::q4_symmetric);REQUIRE(compressed);REQUIRE(compressed->scales[0]==0);compressed->scales[0]=1;compressed->bytes[0]=8;REQUIRE(!dequantize(*compressed));
    auto nan=tensor_test::make({1},{std::numeric_limits<float>::quiet_NaN()});REQUIRE(!quantize(nan.view(),QuantizedFormat::q8_symmetric));auto empty=Tensor::allocate(DType::f32,{0});REQUIRE(empty);auto q=quantize(empty->view(),QuantizedFormat::q8_symmetric);REQUIRE(q);REQUIRE(q->bytes.empty());REQUIRE(dequantize(*q));

    const float largest=std::numeric_limits<float>::max();
    auto extreme=tensor_test::make({3},{largest,-largest,0});
    for(auto format:{QuantizedFormat::q4_symmetric,QuantizedFormat::q8_symmetric}){
        auto owner=quantize(extreme.view(),format); REQUIRE(owner);
        auto restored=dequantize(*owner); REQUIRE(restored);
        const float high=tensor_test::at(restored->view(),{0});
        const float low=tensor_test::at(restored->view(),{1});
        REQUIRE(std::isfinite(high)&&std::isfinite(low));
        REQUIRE(high>0 && low==-high);
        REQUIRE(std::abs(static_cast<double>(high)/largest-1)<2e-7);
        REQUIRE(tensor_test::at(restored->view(),{2})==0);
    }
}
