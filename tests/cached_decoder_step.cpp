// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/cached_decoder_step.hpp>
#include "tensor_training_fixture.hpp"
#include <array>
#include <stop_token>
using namespace cx::tensor;
using namespace tensor_test;
int main(){
    auto residual=fixture({1,2,2},{.1f,.2f,.3f,.4f});
    auto query=fixture({1,2,2,1},{0,0,0,0});
    auto key=fixture({1,1,2,1},{0,0});
    auto value=fixture({1,1,2,1},{2,4});
    auto weight=fixture({2,2},{1,0,0,1});
    auto made=MultiheadKvCache::create(1,1,2,1,1);require(bool(made),"cache create");
    auto cache=std::move(*made);
    CachedDecoderStepOptions options;options.query_heads=2;options.depth=1;
    auto result=cached_decoder_step(residual.view(),query.view(),key.view(),value.view(),cache,{weight.view()},options);
    require(bool(result)&&cache.size()==2,"two-token cached output");
    const float expected[]={2.1f,2.2f,3.3f,3.4f};
    for(std::size_t i=0;i<4;++i)close(at(*result,i),expected[i]);
    auto incremental=MultiheadKvCache::create(1,1,2,1,1);require(bool(incremental),"incremental cache");
    for(std::size_t token=0;token<2;++token){
        auto rl=slice(residual.layout(),1,token,token+1);
        auto ql=slice(query.layout(),2,token,token+1);
        auto kl=slice(key.layout(),2,token,token+1);
        auto vl=slice(value.layout(),2,token,token+1);
        require(bool(rl)&&bool(ql)&&bool(kl)&&bool(vl),"incremental slices");
        auto part=cached_decoder_step({*rl,residual.view().storage},{*ql,query.view().storage},
            {*kl,key.view().storage},{*vl,value.view().storage},*incremental,{weight.view()},options);
        require(bool(part),"incremental decoder step");
        for(std::size_t h=0;h<2;++h)close(at(*part,h),expected[token*2+h]);
    }
    // Capacity, output budget and a pre-requested stop do not publish changes.
    auto before=cache.keys();require(bool(before),"cache keys");
    close(read_f32(*before,std::array<std::size_t,4>{0,0,1,0}).value(),0);
    auto failure=cached_decoder_step(residual.view(),query.view(),key.view(),value.view(),cache,{weight.view()},options);
    require(!failure&&cache.size()==2,"capacity failure preserves cache");
    auto unused=MultiheadKvCache::create(1,1,2,1,1);require(bool(unused),"unused cache");
    options.max_output_bytes=0;
    failure=cached_decoder_step(residual.view(),query.view(),key.view(),value.view(),*unused,{weight.view()},options);
    require(!failure&&unused->size()==0,"budget failure preserves cache");
    options.max_output_bytes=default_max_bytes;
    std::stop_source stop;stop.request_stop();options.stop_token=stop.get_token();
    failure=cached_decoder_step(residual.view(),query.view(),key.view(),value.view(),*unused,{weight.view()},options);
    require(!failure&&failure.error().code==ErrorCode::cancelled&&unused->size()==0,"cancel preserves cache");
    // RoPE must use the absolute cache offset for each head, not the head axis.
    auto rotary=MultiheadKvCache::create(1,1,2,2,2);require(bool(rotary),"rotary cache");
    auto qr=fixture({1,1,1,2},{1,0});auto kr=fixture({1,1,1,2},{1,0});
    auto vr=fixture({1,1,1,2},{2,3});auto rr=fixture({1,1,2},{0,0});
    CachedDecoderStepOptions ro;ro.query_heads=1;ro.depth=2;ro.rotary=true;ro.rotary_dimension=2;
    for(int step=0;step<2;++step){
        auto out=cached_decoder_step(rr.view(),qr.view(),kr.view(),vr.view(),*rotary,{weight.view()},ro);
        require(bool(out),"rotary incremental output");
    }
    auto keys=rotary->keys();require(bool(keys),"rotary active keys");
    close(read_f32(*keys,std::array<std::size_t,4>{0,0,0,0}).value(),1);
    close(read_f32(*keys,std::array<std::size_t,4>{0,0,1,0}).value(),std::cos(1.f));
    close(read_f32(*keys,std::array<std::size_t,4>{0,0,1,1}).value(),std::sin(1.f));
}
