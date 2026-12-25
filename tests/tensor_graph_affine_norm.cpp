// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/autograd.hpp>
#include <cx/tensor/nn.hpp>
#include <array>
#include <cmath>
#include <limits>
#include <stop_token>
using namespace cx::tensor;
template<class T> T take(Result<T> r) { REQUIRE(r); return std::move(*r); }
float at(TensorView v,std::size_t k) {return take(read_f32(v,index_from_linear(v.shape(),k)));}
int main() {
    Graph g;
    auto x=take(g.input(DType::f32,{2,3}));
    auto scale=take(g.input(DType::f32,{2}));
    auto bias=take(g.input(DType::f32,{2}));
    auto wrong=take(g.input(DType::f32,{3}));
    auto mask=take(g.input(DType::u8,{2}));
    GraphParameters p;p.axis=0;p.epsilon=.1f;
    const auto before=g.nodes().size();
    REQUIRE(!g.operation(GraphOp::layer_norm_affine,std::array{x,scale},p));
    REQUIRE(!g.operation(GraphOp::rms_norm_affine,std::array{x,scale,bias},p));
    REQUIRE(!g.operation(GraphOp::layer_norm_affine,std::array{x,wrong,bias},p));
    REQUIRE(!g.operation(GraphOp::layer_norm_affine,std::array{x,scale,wrong},p));
    REQUIRE(!g.operation(GraphOp::rms_norm_affine,std::array{x,mask},p));
    auto invalid=p;invalid.axis=2;
    REQUIRE(!g.operation(GraphOp::rms_norm_affine,std::array{x,scale},invalid));
    invalid=p;invalid.epsilon=0;
    REQUIRE(!g.operation(GraphOp::layer_norm_affine,std::array{x,scale,bias},invalid));
    REQUIRE(g.nodes().size()==before);
    auto ln=take(g.operation(GraphOp::layer_norm_affine,std::array{x,scale,bias},p));
    auto rms=take(g.operation(GraphOp::rms_norm_affine,std::array{x,scale},p));
    auto alias=take(g.operation(GraphOp::layer_norm_affine,std::array{x,scale,scale},p));
    auto xv=tensor_test::make({2,3},{.4,-.2,.9,1.1,.7,-.3});
    auto sv=tensor_test::make({2},{1.4,-.8});
    auto bv=tensor_test::make({2},{.2,-.1});
    auto wv=tensor_test::make({3},{0,0,0});
    auto mv=take(Tensor::allocate(DType::u8,{2}));
    const std::array b{InputBinding{x,xv.view()},InputBinding{scale,sv.view()},InputBinding{bias,bv.view()},
        InputBinding{wrong,wv.view()},InputBinding{mask,mv.view()}};
    auto seed=tensor_test::make({2,3},{.7,-1.2,.3,-.4,.8,1.5});
    const std::array targets{x,scale,bias};std::array<Tensor*,3> tensors{&xv,&sv,&bv};
    for(auto node:{ln,rms,alias}) {
        auto grad=take(differentiate_seeded(g,b,node,seed.view(),targets));
        auto objective=[&]() {
            auto out=take(g.execute(b,std::array{node}));
            REQUIRE(out[0].shape()==Shape({2,3}));
            double total=0;
            for(std::size_t k=0;k<6;++k)total+=static_cast<double>(at(out[0].view(),k))*at(seed.view(),k);
            return total;
        };
        for(std::size_t a=0;a<tensors.size();++a) {
            auto v=tensors[a]->view();auto count=take(elements(v.shape()));
            REQUIRE(grad[a].shape()==v.shape());
            for(std::size_t k=0;k<count;++k) {
                auto index=index_from_linear(v.shape(),k);const float old=at(v,k),step=.001f;
                REQUIRE(write_f32(v,index,old+step));auto hi=objective();
                REQUIRE(write_f32(v,index,old-step));auto lo=objective();
                REQUIRE(write_f32(v,index,old));
                REQUIRE(std::abs(at(grad[a].view(),k)-(hi-lo)/(2*step))<.0005);
            }
        }
    }
    // Non-final axis with constant columns -> normalized zero -> bias broadcast.
    auto constant=tensor_test::make({2,3},{2,4,6,2,4,6});
    auto exact=take(layer_norm_affine(constant.view(),sv.view(),bv.view(),0,.1f));
    for(std::size_t k=0;k<6;++k) REQUIRE(at(exact.view(),k)==(k<3?.2f:-.1f));
    REQUIRE(!layer_norm_affine(xv.view(),wv.view(),bv.view(),0,.1f));
    REQUIRE(!rms_norm_affine(xv.view(),mv.view(),0,.1f));

    Graph empty;
    auto ex=take(empty.input(DType::f32,{0,2}));
    auto es=take(empty.input(DType::f32,{2}));
    auto ebias=take(empty.input(DType::f32,{2}));
    auto er=take(empty.operation(GraphOp::layer_norm_affine,std::array{ex,es,ebias}));
    auto ev=take(Tensor::allocate(DType::f32,{0,2}));
    const std::array eb{InputBinding{ex,ev.view()},InputBinding{es,sv.view()},InputBinding{ebias,bv.view()}};
    auto eo=take(empty.execute(eb,std::array{er}));
    REQUIRE(eo[0].shape()==Shape({0,2}));
    auto eg=take(differentiate_seeded(empty,eb,er,ev.view(),std::array{ex,es,ebias}));
    REQUIRE(eg[0].shape()==Shape({0,2}) && at(eg[1].view(),0)==0 && at(eg[1].view(),1)==0 &&
        at(eg[2].view(),0)==0 && at(eg[2].view(),1)==0);
    std::stop_source cancel;cancel.request_stop();
    auto stopped=differentiate_seeded(g,b,ln,seed.view(),targets,cancel.get_token());
    REQUIRE(!stopped && stopped.error().code==ErrorCode::cancelled);
}
