#include "tensor_test.hpp"
#include <cx/tensor/nn.hpp>
#include <limits>
using namespace cx::tensor;
int main(){auto input=tensor_test::make({2,3},{1,2,3,4,5,6});auto probabilities=softmax(input.view(),1);REQUIRE(probabilities);REQUIRE(tensor_test::near(tensor_test::at(probabilities->view(),{0,0}),0.0900306f));REQUIRE(tensor_test::near(tensor_test::at(probabilities->view(),{1,2}),0.665241f));
    const auto inf=std::numeric_limits<float>::infinity(),nan=std::numeric_limits<float>::quiet_NaN();auto special=tensor_test::make({3,3},{inf,0,inf,-inf,-inf,-inf,1,nan,2});auto p=softmax(special.view(),1);REQUIRE(p);REQUIRE(tensor_test::at(p->view(),{0,0})==0.5f);REQUIRE(tensor_test::at(p->view(),{0,1})==0);REQUIRE(tensor_test::near(tensor_test::at(p->view(),{1,2}),1.0f/3));REQUIRE(std::isnan(tensor_test::at(p->view(),{2,0})));
    auto constant=tensor_test::make({2,3},{7,7,7,-2,-2,-2});auto centered=layer_norm(constant.view(),1,1e-5f),rms=rms_norm(constant.view(),1,0);REQUIRE(centered);REQUIRE(rms);REQUIRE(tensor_test::at(centered->view(),{1,2})==0);REQUIRE(tensor_test::at(rms->view(),{0,0})==1);REQUIRE(tensor_test::at(rms->view(),{1,0})==-1);
    auto table=tensor_test::make({3,2},{1,2,3,4,5,6});const std::size_t ids[]{2,0};auto embedded=embedding(table.view(),ids);REQUIRE(embedded);REQUIRE(tensor_test::at(embedded->view(),{0,0})==5);REQUIRE(tensor_test::at(embedded->view(),{1,1})==2);
    REQUIRE(!softmax(input.view(),2));REQUIRE(!layer_norm(input.view(),1,-1));const std::size_t bad[]{3};REQUIRE(!embedding(table.view(),bad));auto empty=Tensor::allocate(DType::f32,{2,0});REQUIRE(empty);REQUIRE(softmax(empty->view(),1));
}
