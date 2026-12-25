#include "tensor_test.hpp"
#include <cx/tensor/matmul.hpp>
#include <cx/tensor/graph.hpp>
#include <array>
#include <limits>
using namespace cx::tensor;
int main(){auto a=tensor_test::make({2,3},{1,2,3,4,5,6}),b=tensor_test::make({3,2},{7,8,9,10,11,12});auto result=matmul(a.view(),b.view());REQUIRE(result);REQUIRE(result->shape()==Shape({2,2}));REQUIRE(tensor_test::at(result->view(),{0,0})==58);REQUIRE(tensor_test::at(result->view(),{1,1})==154);
    auto batch=tensor_test::make({2,2,3},{1,2,3,4,5,6,7,8,9,10,11,12}),ones=tensor_test::make({1,3,1},{1,1,1});auto broadcast=matmul(batch.view(),ones.view());REQUIRE(broadcast);REQUIRE(broadcast->shape()==Shape({2,2,1}));REQUIRE(tensor_test::at(broadcast->view(),{1,1,0})==33);
    auto left=Tensor::allocate(DType::f32,{2,0}),right=Tensor::allocate(DType::f32,{0,3});REQUIRE(left);REQUIRE(right);auto empty_inner=matmul(left->view(),right->view());REQUIRE(empty_inner);REQUIRE(tensor_test::at(empty_inner->view(),{1,2})==0);
    // F32 finite products can be enormous even when the final answer is small.
    const float max=std::numeric_limits<float>::max();
    auto lhs=tensor_test::make({2,1,3},{max,1,-max,max,2,-max});
    auto rhs=tensor_test::make({1,3,1},{max,1,max});
    auto residual=matmul(lhs.view(),rhs.view(),2*sizeof(float));
    REQUIRE(residual&&residual->shape()==Shape({2,1,1}));
    REQUIRE(tensor_test::at(residual->view(),{0,0,0})==1);
    REQUIRE(tensor_test::at(residual->view(),{1,0,0})==2);
    REQUIRE(!matmul(lhs.view(),rhs.view(),2*sizeof(float)-1));
    // Instrument real Graph delegation with the same broadcast input.
    Graph graph;
    auto gx=graph.input(DType::f32,lhs.shape()),gy=graph.input(DType::f32,rhs.shape());
    REQUIRE(gx&&gy);
    auto out=graph.operation(GraphOp::matmul,std::array{*gx,*gy});REQUIRE(out);
    const std::array bindings{InputBinding{*gx,lhs.view()},InputBinding{*gy,rhs.view()}};
    auto graph_result=graph.execute(bindings,std::array{*out});REQUIRE(graph_result);
    REQUIRE(tensor_test::at((*graph_result)[0].view(),{0,0,0})==1);
    REQUIRE(tensor_test::at((*graph_result)[0].view(),{1,0,0})==2);
    REQUIRE(write_f32(residual->view(),Shape{0,0,0},77));
    REQUIRE(tensor_test::at((*graph_result)[0].view(),{0,0,0})==1);
    const auto inf=std::numeric_limits<float>::infinity();
    auto infinite=tensor_test::make({1,2},{inf,1}),finite=tensor_test::make({2,1},{1,1});
    auto special=matmul(infinite.view(),finite.view());REQUIRE(special&&std::isinf(tensor_test::at(special->view(),{0,0})));
    REQUIRE(write_f32(infinite.view(),Shape{0,1},-inf));
    auto nan=matmul(infinite.view(),finite.view());REQUIRE(nan&&std::isnan(tensor_test::at(nan->view(),{0,0})));
    REQUIRE(!matmul(a.view(),a.view()));REQUIRE(!matmul(a.view(),b.view(),4));
}
