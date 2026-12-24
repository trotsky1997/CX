#include "tensor_test.hpp"
#include <cx/tensor/join.hpp>
#include <array>
using namespace cx::tensor;
int main(){auto a=tensor_test::make({2,1},{1,2}),b=tensor_test::make({2,2},{3,4,5,6});const std::array<TensorView,2> inputs{a.view(),b.view()};auto joined=concatenate(inputs,1);REQUIRE(joined);REQUIRE(joined->shape()==Shape({2,3}));REQUIRE(tensor_test::at(joined->view(),{0,1})==3);REQUIRE(tensor_test::at(joined->view(),{1,2})==6);
    auto x=tensor_test::make({}, {1}),y=tensor_test::make({}, {2});const std::array<TensorView,2> scalars{x.view(),y.view()};auto stacked=stack(scalars,0);REQUIRE(stacked);REQUIRE(stacked->shape()==Shape({2}));REQUIRE(tensor_test::at(stacked->view(),{1})==2);
    auto padded=pad(a.view(),std::array<std::size_t,2>{1,0},std::array<std::size_t,2>{0,1},-1);REQUIRE(padded);REQUIRE(padded->shape()==Shape({3,2}));REQUIRE(tensor_test::at(padded->view(),{0,0})==-1);REQUIRE(tensor_test::at(padded->view(),{1,0})==1);REQUIRE(tensor_test::at(padded->view(),{2,1})==-1);
    auto empty=Tensor::allocate(DType::f32,{0});REQUIRE(empty);auto only_padding=pad(empty->view(),Shape{1},Shape{1},7);REQUIRE(only_padding);REQUIRE(tensor_test::at(only_padding->view(),{1})==7);
    REQUIRE(!concatenate(inputs,0));REQUIRE(!stack(inputs,0));REQUIRE(!concatenate({},0));REQUIRE(!pad(a.view(),Shape{1},Shape{1},0));
}
