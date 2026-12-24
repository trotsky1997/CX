#include "tensor_test.hpp"
#include <cx/tensor/rope.hpp>
#include <limits>
using namespace cx::tensor;
int main(){auto input=tensor_test::make({2,3},{1,0,7,1,0,8});auto result=rope(input.view(),2,0,10000);REQUIRE(result);REQUIRE(tensor_test::at(result->view(),{0,0})==1);REQUIRE(tensor_test::at(result->view(),{0,1})==0);REQUIRE(tensor_test::near(tensor_test::at(result->view(),{1,0}),std::cos(1.0f)));REQUIRE(tensor_test::near(tensor_test::at(result->view(),{1,1}),std::sin(1.0f)));REQUIRE(tensor_test::at(result->view(),{1,2})==8);
    auto copy=rope(input.view(),0,0,10000);REQUIRE(copy);REQUIRE(tensor_test::at(copy->view(),{1,0})==1);auto batched=tensor_test::make({2,1,2},{1,0,0,1});auto shifted=rope(batched.view(),2,1,10000);REQUIRE(shifted);REQUIRE(tensor_test::near(tensor_test::at(shifted->view(),{1,0,0}),-std::sin(1.0f)));
    REQUIRE(!rope(input.view(),1,0,10000));REQUIRE(!rope(input.view(),4,0,10000));REQUIRE(!rope(input.view(),2,0,0));REQUIRE(!rope(input.view(),2,std::numeric_limits<std::size_t>::max(),10000));
}
