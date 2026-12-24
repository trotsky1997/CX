#include "tensor_test.hpp"
#include <cx/tensor/matmul.hpp>
using namespace cx::tensor;
int main(){auto a=tensor_test::make({2,3},{1,2,3,4,5,6}),b=tensor_test::make({3,2},{7,8,9,10,11,12});auto result=matmul(a.view(),b.view());REQUIRE(result);REQUIRE(result->shape()==Shape({2,2}));REQUIRE(tensor_test::at(result->view(),{0,0})==58);REQUIRE(tensor_test::at(result->view(),{1,1})==154);
    auto batch=tensor_test::make({2,2,3},{1,2,3,4,5,6,7,8,9,10,11,12}),ones=tensor_test::make({1,3,1},{1,1,1});auto broadcast=matmul(batch.view(),ones.view());REQUIRE(broadcast);REQUIRE(broadcast->shape()==Shape({2,2,1}));REQUIRE(tensor_test::at(broadcast->view(),{1,1,0})==33);
    auto left=Tensor::allocate(DType::f32,{2,0}),right=Tensor::allocate(DType::f32,{0,3});REQUIRE(left);REQUIRE(right);auto empty_inner=matmul(left->view(),right->view());REQUIRE(empty_inner);REQUIRE(tensor_test::at(empty_inner->view(),{1,2})==0);
    REQUIRE(!matmul(a.view(),a.view()));REQUIRE(!matmul(a.view(),b.view(),4));
}
