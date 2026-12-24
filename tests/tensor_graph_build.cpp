#include "tensor_test.hpp"
#include <cx/tensor/graph.hpp>
#include <array>
using namespace cx::tensor;
int main(){Graph graph;auto a=graph.input(DType::f32,{2,1}),b=graph.input(DType::f32,{1,3});REQUIRE(a);REQUIRE(b);auto sum=graph.operation(GraphOp::add,std::array{*a,*b});REQUIRE(sum);REQUIRE(graph.nodes()[*sum].shape==Shape({2,3}));auto loss=graph.operation(GraphOp::sum,std::array{*sum});REQUIRE(loss);REQUIRE(graph.nodes()[*loss].shape.empty());
    auto count=graph.nodes().size();REQUIRE(!graph.operation(GraphOp::add,std::array{*a}));REQUIRE(!graph.operation(GraphOp::add,std::array{*a,NodeId{999}}));REQUIRE(graph.nodes().size()==count);
    auto matrix=graph.input(DType::f32,{3,4});REQUIRE(matrix);auto product=graph.operation(GraphOp::matmul,std::array{*sum,*matrix});REQUIRE(product);REQUIRE(graph.nodes()[*product].shape==Shape({2,4}));
    auto integer=graph.input(DType::i32,{1});REQUIRE(integer);REQUIRE(!graph.operation(GraphOp::relu,std::array{*integer}));Graph limited(1);REQUIRE(limited.input(DType::f32,{1}));REQUIRE(!limited.input(DType::f32,{1}));
}
