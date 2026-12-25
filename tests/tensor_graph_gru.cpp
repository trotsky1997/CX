// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/autograd.hpp>
#include <array>
#include <cmath>
#include <stop_token>
using namespace cx::tensor;
template<class T> T take(Result<T> r) { REQUIRE(r); return std::move(*r); }
float at(TensorView v,std::size_t k) {return take(read_f32(v,index_from_linear(v.shape(),k)));}
int main() {
    Graph g;
    auto x=take(g.input(DType::f32,{1,2}));
    auto h=take(g.input(DType::f32,{1,2}));
    auto wi=take(g.input(DType::f32,{6,2}));
    auto wh=take(g.input(DType::f32,{6,2}));
    auto bi=take(g.input(DType::f32,{6}));
    auto bh=take(g.input(DType::f32,{6}));
    auto wrong=take(g.input(DType::f32,{1,3}));
    auto mask=take(g.input(DType::u8,{6,2}));
    auto before=g.nodes().size();
    REQUIRE(!g.operation(GraphOp::gru_cell,std::array{x,h,wi}));
    REQUIRE(!g.operation(GraphOp::gru_cell,std::array{x,wrong,wi,wh}));
    REQUIRE(!g.operation(GraphOp::gru_cell,std::array{x,h,wi,mask}));
    REQUIRE(!g.operation(GraphOp::gru_cell,std::array{x,h,wi,wh,x}));
    GraphParameters p;p.gru_recurrent_bias_only=true;
    REQUIRE(!g.operation(GraphOp::gru_cell,std::array{x,h,wi,wh},p));
    REQUIRE(!g.operation(GraphOp::gru_cell,std::array{x,h,wi,wh,bi,bh},p));
    REQUIRE(g.nodes().size()==before);
    auto both=take(g.operation(GraphOp::gru_cell,std::array{x,h,wi,wh,bi,bh}));
    auto no=take(g.operation(GraphOp::gru_cell,std::array{x,h,wi,wh}));
    auto input_only=take(g.operation(GraphOp::gru_cell,std::array{x,h,wi,wh,bi}));
    auto recur_only=take(g.operation(GraphOp::gru_cell,std::array{x,h,wi,wh,bh},p));
    auto xv=tensor_test::make({1,2},{.3,-.8});
    auto hv=tensor_test::make({1,2},{.4,.7});
    auto wiv=tensor_test::make({6,2},{.1,-.2,.3,.4,.5,.2,-.3,.2,.5,-.4,.3,.6});
    auto whv=tensor_test::make({6,2},{-.1,.2,.3,-.4,.2,.1,-.5,.3,.4,-.7,.6,-.2});
    auto biv=tensor_test::make({6},{.1,.2,.3,-.4,.2,-.1});
    auto bhv=tensor_test::make({6},{-.2,.3,.1,.5,-.3,.1});
    auto wv=tensor_test::make({1,3},{0,0,0});
    auto mv=take(Tensor::allocate(DType::u8,{6,2}));
    const std::array b{InputBinding{x,xv.view()},InputBinding{h,hv.view()},InputBinding{wi,wiv.view()},
        InputBinding{wh,whv.view()},InputBinding{bi,biv.view()},InputBinding{bh,bhv.view()},
        InputBinding{wrong,wv.view()},InputBinding{mask,mv.view()}};
    auto seed=tensor_test::make({1,2},{.7,-1.3});
    const std::array targets{x,h,wi,wh,bi,bh};
    std::array<Tensor*,6> tensors{&xv,&hv,&wiv,&whv,&biv,&bhv};
    // Each graph arity/bias mode follows native reset-before-matrix semantics.
    // Compare all 40 derivatives in six operands against finite differences.
    for(auto node:{both,no,input_only,recur_only}) {
        auto grad=take(differentiate_seeded(g,b,node,seed.view(),targets));
        auto objective=[&]() {
            auto out=take(g.execute(b,std::array{node}));
            REQUIRE(out[0].shape()==Shape({1,2}));
            return .7f*at(out[0].view(),0)-1.3f*at(out[0].view(),1);
        };
        for(std::size_t a=0;a<tensors.size();++a) {
            auto v=tensors[a]->view();
            auto count=take(elements(v.shape()));
            REQUIRE(grad[a].shape()==v.shape());
            for(std::size_t k=0;k<count;++k) {
                const auto index=index_from_linear(v.shape(),k);
                const float old=at(v,k), step=.001f;
                REQUIRE(write_f32(v,index,old+step));
                const auto hi=objective();
                REQUIRE(write_f32(v,index,old-step));
                const auto lo=objective();
                REQUIRE(write_f32(v,index,old));
                REQUIRE(std::abs(at(grad[a].view(),k)-(hi-lo)/(2*step))<.0003f);
            }
        }
    }
    // Explicit cross-hidden reset example: r[1] gates h[1] even
    // when candidate output row 0 reads that coordinate.
    auto reset_x=tensor_test::make({1,2},{0,0});
    auto reset_h=tensor_test::make({1,2},{1,2});
    auto reset_wi=tensor_test::make({6,2},{0,0,0,0,0,0,0,0,0,0,0,0});
    auto reset_wh=tensor_test::make({6,2},{0,0,0,0,0,0,0,0,0,2,0,0});
    auto reset_bi=tensor_test::make({6},{0,0,0,1,0,0});
    auto reset_bh=tensor_test::make({6},{0,0,0,0,0,0});
    const std::array rb{InputBinding{x,reset_x.view()},InputBinding{h,reset_h.view()},InputBinding{wi,reset_wi.view()},
        InputBinding{wh,reset_wh.view()},InputBinding{bi,reset_bi.view()},InputBinding{bh,reset_bh.view()},
        InputBinding{wrong,wv.view()},InputBinding{mask,mv.view()}};
    auto out=take(g.execute(rb,std::array{both}));
    const float sig=1.f/(1.f+std::exp(-1.f));
    REQUIRE(std::abs(at(out[0].view(),0)-(.5f+.5f*std::tanh(4*sig)))<1e-6f);
    REQUIRE(at(out[0].view(),1)==1);
    std::stop_source cancel;cancel.request_stop();
    auto stopped=g.execute(b,std::array{both},cancel.get_token());
    REQUIRE(!stopped && stopped.error().code==ErrorCode::cancelled);
}
