#include "tensor_test.hpp"
#include <cx/tensor/autograd.hpp>
#include <array>
using namespace cx::tensor;
int main(){Graph graph;auto x=graph.input(DType::f32,{2,1}),y=graph.input(DType::f32,{1,3}),dead=graph.input(DType::f32,{2});REQUIRE(x);REQUIRE(y);REQUIRE(dead);auto product=graph.operation(GraphOp::mul,std::array{*x,*y});REQUIRE(product);auto loss=graph.operation(GraphOp::sum,std::array{*product});REQUIRE(loss);
    auto xv=tensor_test::make({2,1},{1,2}),yv=tensor_test::make({1,3},{10,20,30});const std::array bindings{InputBinding{*x,xv.view()},InputBinding{*y,yv.view()}};
    auto gradients=differentiate(graph,bindings,*loss,std::array{*x,*y,*dead,*x});REQUIRE(gradients);REQUIRE(tensor_test::at((*gradients)[0].view(),{0,0})==60);REQUIRE(tensor_test::at((*gradients)[1].view(),{0,2})==3);REQUIRE(tensor_test::at((*gradients)[2].view(),{1})==0);
    REQUIRE(write_f32((*gradients)[0].view(),Shape{0,0},0));REQUIRE(tensor_test::at((*gradients)[3].view(),{0,0})==60);
    Graph squared;auto v=squared.input(DType::f32,{2});REQUIRE(v);auto square=squared.operation(GraphOp::mul,std::array{*v,*v});REQUIRE(square);auto total=squared.operation(GraphOp::sum,std::array{*square});REQUIRE(total);auto values=tensor_test::make({2},{1,2});auto derivative=differentiate(squared,std::array{InputBinding{*v,values.view()}},*total,std::array{*v});REQUIRE(derivative);REQUIRE(tensor_test::at((*derivative)[0].view(),{1})==4);
    Graph mm;auto a=mm.input(DType::f32,{2,2}),b=mm.input(DType::f32,{2,1});REQUIRE(a);REQUIRE(b);auto ab=mm.operation(GraphOp::matmul,std::array{*a,*b});REQUIRE(ab);auto sum=mm.operation(GraphOp::sum,std::array{*ab});REQUIRE(sum);auto av=tensor_test::make({2,2},{1,2,3,4}),bv=tensor_test::make({2,1},{3,4});auto backward=differentiate(mm,std::array{InputBinding{*a,av.view()},InputBinding{*b,bv.view()}},*sum,std::array{*a,*b});REQUIRE(backward);REQUIRE(tensor_test::at((*backward)[0].view(),{1,0})==3);REQUIRE(tensor_test::at((*backward)[0].view(),{0,1})==4);REQUIRE(tensor_test::at((*backward)[1].view(),{0,0})==4);REQUIRE(tensor_test::at((*backward)[1].view(),{1,0})==6);
    std::stop_source stopped;stopped.request_stop();REQUIRE(!differentiate(graph,bindings,*loss,std::array{*x},stopped.get_token()));
}
