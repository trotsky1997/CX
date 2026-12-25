// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/autograd.hpp>
#include <cx/tensor/recurrent.hpp>
#include <array>
#include <cmath>
#include <stop_token>
using namespace cx::tensor;
template<class T> T take(Result<T> r) { REQUIRE(r); return std::move(*r); }
float at(TensorView v,std::size_t k) {return take(read_f32(v,index_from_linear(v.shape(),k)));}
int main() {
    Graph g;
    auto x=take(g.input(DType::f32,{1,2}));auto h=take(g.input(DType::f32,{1,2}));
    auto c=take(g.input(DType::f32,{1,2}));auto wi=take(g.input(DType::f32,{8,2}));
    auto wh=take(g.input(DType::f32,{8,2}));auto bi=take(g.input(DType::f32,{8}));
    auto bh=take(g.input(DType::f32,{8}));auto wrong=take(g.input(DType::f32,{1,3}));
    auto mask=take(g.input(DType::u8,{8,2}));
    auto before=g.nodes().size();
    REQUIRE(!g.operation(GraphOp::lstm_hidden,std::array{x,h,c,wi}));
    REQUIRE(!g.operation(GraphOp::lstm_hidden,std::array{x,h,wrong,wi,wh}));
    REQUIRE(!g.operation(GraphOp::lstm_cell_state,std::array{x,h,c,wi,mask}));
    REQUIRE(!g.operation(GraphOp::lstm_cell_state,std::array{x,h,c,wi,wh,x}));
    GraphParameters p;p.lstm_recurrent_bias_only=true;
    REQUIRE(!g.operation(GraphOp::lstm_hidden,std::array{x,h,c,wi,wh},p));
    REQUIRE(!g.operation(GraphOp::lstm_hidden,std::array{x,h,c,wi,wh,bi,bh},p));
    REQUIRE(g.nodes().size()==before);
    std::vector<NodeId> all;
    for(auto op:{GraphOp::lstm_hidden,GraphOp::lstm_cell_state}) {
        all.push_back(take(g.operation(op,std::array{x,h,c,wi,wh})));
        all.push_back(take(g.operation(op,std::array{x,h,c,wi,wh,bi})));
        all.push_back(take(g.operation(op,std::array{x,h,c,wi,wh,bh},p)));
        all.push_back(take(g.operation(op,std::array{x,h,c,wi,wh,bi,bh})));
    }
    auto xv=tensor_test::make({1,2},{.3,-.8});auto hv=tensor_test::make({1,2},{.4,.7});
    auto cv=tensor_test::make({1,2},{.9,-.2});
    auto wiv=tensor_test::make({8,2},{.1,-.2,.3,.4,.5,.2,-.3,.2,.5,-.4,.3,.6,.2,-.1,.4,.3});
    auto whv=tensor_test::make({8,2},{-.1,.2,.3,-.4,.2,.1,-.5,.3,.4,-.7,.6,-.2,.5,.2,-.1,.3});
    auto biv=tensor_test::make({8},{.1,.2,.3,-.4,.2,-.1,.1,.2});
    auto bhv=tensor_test::make({8},{-.2,.3,.1,.5,-.3,.1,-.1,.2});
    auto wv=tensor_test::make({1,3},{0,0,0});auto mv=take(Tensor::allocate(DType::u8,{8,2}));
    const std::array b{InputBinding{x,xv.view()},InputBinding{h,hv.view()},InputBinding{c,cv.view()},
        InputBinding{wi,wiv.view()},InputBinding{wh,whv.view()},InputBinding{bi,biv.view()},InputBinding{bh,bhv.view()},
        InputBinding{wrong,wv.view()},InputBinding{mask,mv.view()}};
    auto seed=tensor_test::make({1,2},{.7,-1.3});
    const std::array targets{x,h,c,wi,wh,bi,bh};std::array<Tensor*,7> tensors{&xv,&hv,&cv,&wiv,&whv,&biv,&bhv};
    // Independent finite differences for all 54 scalar operands × eight modes.
    for(auto node:all) {
        auto grad=take(differentiate_seeded(g,b,node,seed.view(),targets));
        auto objective=[&]() {
            auto out=take(g.execute(b,std::array{node}));
            REQUIRE(out[0].shape()==Shape({1,2}));
            return .7f*at(out[0].view(),0)-1.3f*at(out[0].view(),1);
        };
        for(std::size_t a=0;a<tensors.size();++a) {
            auto v=tensors[a]->view();auto count=take(elements(v.shape()));
            REQUIRE(grad[a].shape()==v.shape());
            for(std::size_t k=0;k<count;++k) {
                auto index=index_from_linear(v.shape(),k);const float old=at(v,k),step=.001f;
                REQUIRE(write_f32(v,index,old+step));auto hi=objective();
                REQUIRE(write_f32(v,index,old-step));auto lo=objective();
                REQUIRE(write_f32(v,index,old));
                REQUIRE(std::abs(at(grad[a].view(),k)-(hi-lo)/(2*step))<.00035f);
            }
        }
    }
    // Two output graph nodes compose and add their separate upstream paths.
    auto sum=take(g.operation(GraphOp::add,std::array{all[3],all[7]}));
    auto both=take(differentiate_seeded(g,b,sum,seed.view(),targets));
    auto hg=take(differentiate_seeded(g,b,all[3],seed.view(),targets));
    auto cg=take(differentiate_seeded(g,b,all[7],seed.view(),targets));
    for(std::size_t a=0;a<targets.size();++a)
        for(std::size_t k=0;k<take(elements(both[a].shape()));++k)
            REQUIRE(std::abs(at(both[a].view(),k)-at(hg[a].view(),k)-at(cg[a].view(),k))<1e-6f);
    // Neutral gates: c1=.5*c0 and h1=.5*tanh(c1).
    auto zeros=take(Tensor::zeros(DType::f32,{8,2}));
    const std::array neutral{InputBinding{x,xv.view()},InputBinding{h,hv.view()},InputBinding{c,cv.view()},
        InputBinding{wi,zeros.view()},InputBinding{wh,zeros.view()},InputBinding{bi,biv.view()},InputBinding{bh,bhv.view()},
        InputBinding{wrong,wv.view()},InputBinding{mask,mv.view()}};
    auto r=take(g.execute(neutral,std::array{all[0],all[4]}));
    REQUIRE(std::abs(at(r[0].view(),0)-.5f*std::tanh(.45f))<1e-6f);
    REQUIRE(std::abs(at(r[1].view(),0)-.45f)<1e-6f);
    std::stop_source cancel;cancel.request_stop();
    auto stopped=lstm_cell_backward(xv.view(),hv.view(),cv.view(),LstmWeights{wiv.view(),whv.view(),{},{}},seed.view(),
        LstmOutput::hidden,cancel.get_token());
    REQUIRE(!stopped && stopped.error().code==ErrorCode::cancelled);
    auto bad=lstm_cell_backward(xv.view(),hv.view(),cv.view(),LstmWeights{wiv.view(),whv.view(),{},{}},wv.view(),
        LstmOutput::hidden);
    REQUIRE(!bad && bad.error().code==ErrorCode::incompatible_shape);
}
