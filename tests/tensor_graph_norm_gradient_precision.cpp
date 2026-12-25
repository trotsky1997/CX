// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/autograd.hpp>
#include <array>
#include <cmath>
using namespace cx::tensor;
template<class T,class E> T take(std::expected<T,E> r){REQUIRE(r);return std::move(*r);}
int main(){
    // Two independently normalized columns. At negligible positive epsilon, the radial
    // projection has near-zero VJP for either norm despite large seeds.
    constexpr float scale=1073741824.f;
    auto x=tensor_test::make({3,2},{1,2,2,4,4,8});
    auto rms_seed=tensor_test::make({3,2},{scale,2*scale,2*scale,4*scale,4*scale,8*scale});
    auto ln_seed=tensor_test::make({3,2},{-4*scale,-4*scale,-scale,-scale,5*scale,5*scale});
    Graph graph;auto id=take(graph.input(DType::f32,{3,2}));
    GraphParameters p;p.axis=0;p.epsilon=1e-20f;
    auto r=take(graph.operation(GraphOp::rms_norm,std::array{id},p)),l=take(graph.operation(GraphOp::layer_norm,std::array{id},p));
    auto doubled=take(graph.operation(GraphOp::add,std::array{r,r}));
    const std::array binds{InputBinding{id,x.view()}};
    auto evaluate=take(graph.execute(binds,std::array{r,l}));
    REQUIRE(evaluate[0].shape()==Shape({3,2}) && evaluate[1].shape()==Shape({3,2}));
    for(auto node:{r,l,doubled}){
        const TensorView seed=node==l?ln_seed.view():rms_seed.view();
        auto result=take(differentiate_seeded(graph,binds,node,seed,std::array{id}));
        REQUIRE(result[0].shape()==Shape({3,2}));
        for(std::size_t k=0;k<6;++k)REQUIRE(std::abs(take(read_f32(result[0].view(),index_from_linear({3,2},k))))<1e-4f);
    }
    auto normal_seed=tensor_test::make({3,2},{1,2,3,4,5,6});
    auto gradient=take(differentiate_seeded(graph,binds,r,normal_seed.view(),std::array{id}));
    REQUIRE(std::abs(take(read_f32(gradient[0].view(),Shape{0,0})))>.01f);
    const auto old=take(read_f32(gradient[0].view(),Shape{0,0}));
    auto malformed=tensor_test::make({2},{1,2});
    REQUIRE(!differentiate_seeded(graph,binds,r,malformed.view(),std::array{id}));
    std::stop_source stop;stop.request_stop();auto failed=differentiate_seeded(graph,binds,l,ln_seed.view(),std::array{id},stop.get_token());
    REQUIRE(!failed && failed.error().code==ErrorCode::cancelled);
    REQUIRE(take(read_f32(gradient[0].view(),Shape{0,0}))==old && tensor_test::at(x.view(),{0,0})==1);
    GraphParameters invalid=p;invalid.axis=2;const auto count=graph.nodes().size();REQUIRE(!graph.operation(GraphOp::rms_norm,std::array{id},invalid));REQUIRE(graph.nodes().size()==count); invalid=p;invalid.epsilon=0;REQUIRE(!graph.operation(GraphOp::layer_norm,std::array{id},invalid));REQUIRE(graph.nodes().size()==count);
}
