// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/autograd.hpp>
#include <cx/tensor/attention.hpp>
#include <array>
#include <cmath>
#include <limits>
#include <stop_token>
using namespace cx::tensor;
template<class T> T take(Result<T> r){REQUIRE(r);return std::move(*r);}
float at(TensorView v,std::size_t i){return take(read_f32(v,index_from_linear(v.shape(),i)));}
int main() {
    Graph g;
    auto q=take(g.input(DType::f32,{2,2,1})),k=take(g.input(DType::f32,{2,3,1})),
         v=take(g.input(DType::f32,{2,3,2})),m=take(g.input(DType::f32,{2,1,3}));
    auto wrong=take(g.input(DType::f32,{3,1})),mask_wrong=take(g.input(DType::f32,{3,1,3}));
    auto before=g.nodes().size();
    REQUIRE(!g.scaled_dot_product_attention(q,k,999));
    REQUIRE(!g.scaled_dot_product_attention(q,wrong,v));
    REQUIRE(!g.scaled_dot_product_attention(q,k,v,mask_wrong));
    REQUIRE(!g.scaled_dot_product_attention(q,k,v,m,true,std::numeric_limits<std::size_t>::max()));
    REQUIRE(g.nodes().size()==before);
    auto output=take(g.scaled_dot_product_attention(q,k,v,m,true,1));
    REQUIRE(g.nodes().size()==before+6);
    auto qv=tensor_test::make({2,2,1},{.2,.4,-.1,.7});
    auto kv=tensor_test::make({2,3,1},{.3,-.6,.9,-.4,.8,.2});
    auto vv=tensor_test::make({2,3,2},{.5,.1,-.7,.2,.3,.8,-.3,.2,.6,-.1,.4,.7});
    auto mv=tensor_test::make({2,1,3},{.1,-.2,.3,.4,-.3,.1});
    auto wv=take(Tensor::allocate(DType::f32,{3,1})),mw=take(Tensor::allocate(DType::f32,{3,1,3}));
    const std::array b{InputBinding{q,qv.view()},InputBinding{k,kv.view()},InputBinding{v,vv.view()},InputBinding{m,mv.view()},InputBinding{wrong,wv.view()},InputBinding{mask_wrong,mw.view()}};
    AttentionOptions opts;opts.causal=true;opts.causal_offset=1;opts.additive_mask=mv.view();
    auto native=take(scaled_dot_product_attention(qv.view(),kv.view(),vv.view(),opts));
    auto result=take(g.execute(b,std::array{output}));
    REQUIRE(result[0].shape()==Shape({2,2,2}));
    for(std::size_t i=0;i<8;++i) REQUIRE(std::abs(at(result[0].view(),i)-at(native.view(),i))<1e-6);
    auto seed=tensor_test::make({2,2,2},{.2,-.8,.1,.7,.3,-.2,.6,-.4});
    auto grad=take(differentiate_seeded(g,b,output,seed.view(),std::array{q,k,v,m}));
    auto objective=[&](){auto o=take(g.execute(b,std::array{output}));double total=0;for(std::size_t i=0;i<8;++i)total+=static_cast<double>(at(o[0].view(),i))*at(seed.view(),i);return total;};
    std::array<Tensor*,4> values{&qv,&kv,&vv,&mv};
    for(std::size_t n=0;n<values.size();++n) {
        auto view=values[n]->view();REQUIRE(grad[n].shape()==view.shape());
        for(std::size_t i=0;i<take(elements(view.shape()));++i) {
            auto ix=index_from_linear(view.shape(),i);float old=at(view,i),step=.001f;
            REQUIRE(write_f32(view,ix,old+step));double hi=objective();
            REQUIRE(write_f32(view,ix,old-step));double lo=objective();
            REQUIRE(write_f32(view,ix,old));
            REQUIRE(std::abs(at(grad[n].view(),i)-(hi-lo)/(2*step))<.0002);
        }
    }
    // Rank-2 query with rank-3 single-batch key, rank-2 value and hard mask.
    Graph single;auto sq=take(single.input(DType::f32,{2,1})),sk=take(single.input(DType::f32,{1,2,1})),
        sv=take(single.input(DType::f32,{2,1})),sm=take(single.input(DType::f32,{2,2}));
    auto so=take(single.scaled_dot_product_attention(sq,sk,sv,sm));
    const float inf=std::numeric_limits<float>::infinity();
    auto sqv=tensor_test::make({2,1},{0,0}),skv=tensor_test::make({1,2,1},{1,2}),
        svv=tensor_test::make({2,1},{3,7}),smv=tensor_test::make({2,2},{0,-inf,-inf,-inf});
    const std::array sb{InputBinding{sq,sqv.view()},InputBinding{sk,skv.view()},InputBinding{sv,svv.view()},InputBinding{sm,smv.view()}};
    auto sr=take(single.execute(sb,std::array{so}));REQUIRE(sr[0].shape()==Shape({2,1}) && at(sr[0].view(),0)==3 && at(sr[0].view(),1)==0);
    auto ss=tensor_test::make({2,1},{2,9});auto sg=take(differentiate_seeded(single,sb,so,ss.view(),std::array{sq,sk,sv,sm}));
    REQUIRE(at(sg[2].view(),0)==2 && at(sg[2].view(),1)==0);
    for(std::size_t a:{0,1,3})for(std::size_t i=0;i<take(elements(sg[a].shape()));++i)REQUIRE(at(sg[a].view(),i)==0);
    Graph limited(7);auto lq=take(limited.input(DType::f32,{2,1})),lk=take(limited.input(DType::f32,{2,1})),lv=take(limited.input(DType::f32,{2,1}));
    REQUIRE(!limited.scaled_dot_product_attention(lq,lk,lv));REQUIRE(limited.nodes().size()==3);
    std::stop_source cancel;cancel.request_stop();auto stopped=differentiate_seeded(g,b,output,seed.view(),std::array{q,k,v,m},cancel.get_token());REQUIRE(!stopped && stopped.error().code==ErrorCode::cancelled);
}
