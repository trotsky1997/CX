// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/autograd.hpp>
#include <array>
#include <cmath>
#include <limits>
#include <stop_token>
using namespace cx::tensor;
template<class T> T take(Result<T> r) { REQUIRE(r); return std::move(*r); }
void check(TensorView v,const Shape& shape,std::initializer_list<float> values) {
    REQUIRE(v.dtype()==DType::f32 && v.shape()==shape && elements(shape).value()==values.size());
    std::size_t i=0;
    for(auto e:values) REQUIRE(std::abs(take(read_f32(v,index_from_linear(shape,i++)))-e)<1e-6f);
}
int main() {
    const float inf=std::numeric_limits<float>::infinity(), nan=std::numeric_limits<float>::quiet_NaN();
    Graph g;
    auto x=take(g.input(DType::f32,{3,3}));
    auto rank=take(g.input(DType::f32,{3}));
    auto mask=take(g.input(DType::u8,{3,3}));
    GraphParameters p;p.nll_labels={1,99,0};p.ignored_class_id=99;
    const auto before=g.nodes().size();
    REQUIRE(!g.operation(GraphOp::negative_log_likelihood,std::array{x,rank},p));
    REQUIRE(!g.operation(GraphOp::negative_log_likelihood,std::array{rank},p));
    REQUIRE(!g.operation(GraphOp::negative_log_likelihood,std::array{mask},p));
    auto invalid=p;invalid.nll_labels.pop_back();
    REQUIRE(!g.operation(GraphOp::negative_log_likelihood,std::array{x},invalid));
    invalid=p;invalid.nll_labels[0]=3;
    REQUIRE(!g.operation(GraphOp::negative_log_likelihood,std::array{x},invalid));
    REQUIRE(g.nodes().size()==before);
    auto loss=take(g.operation(GraphOp::negative_log_likelihood,std::array{x},p));
    p.nll_labels={99,99,99};
    auto strict=take(g.operation(GraphOp::negative_log_likelihood,std::array{x},p));
    p.class_empty_zero=true;
    auto zero=take(g.operation(GraphOp::negative_log_likelihood,std::array{x},p));
    auto xv=tensor_test::make({3,3},{nan,-2,inf,nan,inf,-inf,-4,0,nan});
    auto rv=tensor_test::make({3},{0,0,0});
    auto mv=take(Tensor::allocate(DType::u8,{3,3}));
    const std::array b{InputBinding{x,xv.view()},InputBinding{rank,rv.view()},InputBinding{mask,mv.view()}};
    auto r=take(g.execute(b,std::array{loss}));
    check(r[0].view(),{},{3});
    auto seed=tensor_test::make({}, {2});
    auto vg=take(differentiate_seeded(g,b,loss,seed.view(),std::array{x}));
    check(vg[0].view(),{3,3},{0,-1,0,0,0,0,-1,0,0});
    auto iseed=tensor_test::make({}, {inf});
    auto ig=take(differentiate_seeded(g,b,loss,iseed.view(),std::array{x}));
    for(std::size_t k=0;k<9;++k) {
        auto v=take(read_f32(ig[0].view(),index_from_linear({3,3},k)));
        if(k==1||k==6) REQUIRE(v==-inf); else REQUIRE(v==0);
    }
    auto bad=g.execute(b,std::array{strict});
    REQUIRE(!bad && bad.error().code==ErrorCode::invalid_data);
    auto z=take(g.execute(b,std::array{zero}));
    check(z[0].view(),{},{0});
    auto zg=take(differentiate_seeded(g,b,zero,iseed.view(),std::array{x}));
    check(zg[0].view(),{3,3},{0,0,0,0,0,0,0,0,0});
    REQUIRE(write_f32(xv.view(),Shape{0,1},-inf));
    auto nf=take(g.execute(b,std::array{loss}));
    REQUIRE(take(read_f32(nf[0].view(),Shape{}))==inf);
    vg=take(differentiate_seeded(g,b,loss,seed.view(),std::array{x}));
    check(vg[0].view(),{3,3},{0,-1,0,0,0,0,-1,0,0});
    REQUIRE(write_f32(xv.view(),Shape{0,1},nan));
    auto n=take(g.execute(b,std::array{loss}));
    REQUIRE(std::isnan(take(read_f32(n[0].view(),Shape{}))));
    std::stop_source cancel;cancel.request_stop();
    auto stopped=differentiate_seeded(g,b,loss,seed.view(),std::array{x},cancel.get_token());
    REQUIRE(!stopped && stopped.error().code==ErrorCode::cancelled);

    // Explicit log_softmax composition, not implicit normalization.
    Graph composed;
    auto a=take(composed.input(DType::f32,{2,3}));
    auto lp=take(composed.operation(GraphOp::log_softmax,std::array{a}));
    GraphParameters np;np.nll_labels={2,99};np.ignored_class_id=99;
    auto l=take(composed.operation(GraphOp::negative_log_likelihood,std::array{lp},np));
    auto av=tensor_test::make({2,3},{0,0,0,0,0,0});
    const std::array ab{InputBinding{a,av.view()}};
    auto cr=take(composed.execute(ab,std::array{l}));
    check(cr[0].view(),{},{std::log(3.f)});
    auto cg=take(differentiate_seeded(composed,ab,l,seed.view(),std::array{a,lp}));
    check(cg[0].view(),{2,3},{2.f/3,2.f/3,-4.f/3,0,0,0});
    check(cg[1].view(),{2,3},{0,0,-2,0,0,0});
    Graph empty;
    auto em=take(empty.input(DType::f32,{0,3}));
    GraphParameters ep;ep.class_empty_zero=true;
    auto el=take(empty.operation(GraphOp::negative_log_likelihood,std::array{em},ep));
    auto emv=take(Tensor::allocate(DType::f32,{0,3}));
    const std::array eb{InputBinding{em,emv.view()}};
    auto er=take(empty.execute(eb,std::array{el}));
    check(er[0].view(),{},{0});
    auto eg=take(differentiate_seeded(empty,eb,el,seed.view(),std::array{em}));
    check(eg[0].view(),{0,3},{});
}
