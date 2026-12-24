#include "tensor_test.hpp"
#include <cx/tensor/graph.hpp>
#include <array>
#include <stop_token>
using namespace cx::tensor;
int main(){Graph graph;auto input=graph.input(DType::f32,{2,2}),unused=graph.input(DType::f32,{10});REQUIRE(input);REQUIRE(unused);auto constant=graph.constant(tensor_test::make({}, {2}));REQUIRE(constant);auto product=graph.operation(GraphOp::mul,std::array{*input,*constant});REQUIRE(product);auto loss=graph.operation(GraphOp::sum,std::array{*product});REQUIRE(loss);
    auto owner=tensor_test::make({2,2},{1,2,3,4});auto layout=transpose(owner.layout(),std::array<std::size_t,2>{1,0});REQUIRE(layout);const std::array bindings{InputBinding{*input,{*layout,owner.view().storage}}};
    auto output=graph.execute(bindings,std::array{*product,*loss,*product});REQUIRE(output);REQUIRE(output->size()==3);REQUIRE(tensor_test::at((*output)[0].view(),{0,1})==6);REQUIRE(tensor_test::at((*output)[1].view(),{})==20);REQUIRE(write_f32((*output)[0].view(),Shape{0,0},99));REQUIRE(tensor_test::at((*output)[2].view(),{0,0})==2);
    REQUIRE(!graph.execute({},std::array{*loss}));REQUIRE(!graph.execute(std::array{bindings[0],bindings[0]},std::array{*loss}));REQUIRE(!graph.execute(bindings,std::array{NodeId{999}}));
    std::stop_source cancellation;cancellation.request_stop();REQUIRE(!graph.execute(bindings,std::array{*loss},cancellation.get_token()));
}
