#include "tensor_test.hpp"
#include <cx/tensor/attention.hpp>
#include <limits>
#include <array>
#include <cx/tensor/kv_cache.hpp>
using namespace cx::tensor;
int main(){auto q=tensor_test::make({1,1},{0}),k=tensor_test::make({3,1},{0,0,0}),v=tensor_test::make({3,2},{1,10,2,20,3,30});auto average=scaled_dot_product_attention(q.view(),k.view(),v.view());REQUIRE(average);REQUIRE(average->shape()==Shape({1,2}));REQUIRE(tensor_test::at(average->view(),{0,0})==2);REQUIRE(tensor_test::at(average->view(),{0,1})==20);
    const auto inf=std::numeric_limits<float>::infinity(),nan=std::numeric_limits<float>::quiet_NaN();auto one=tensor_test::make({1,1},{1}),special_keys=tensor_test::make({3,1},{inf,inf,0}),values=tensor_test::make({3,1},{2,6,100});auto positive=scaled_dot_product_attention(one.view(),special_keys.view(),values.view());REQUIRE(positive);REQUIRE(tensor_test::at(positive->view(),{0,0})==4);
    auto negative_keys=tensor_test::make({2,1},{-inf,-inf}),negative_values=tensor_test::make({2,1},{2,6});auto negative=scaled_dot_product_attention(one.view(),negative_keys.view(),negative_values.view());REQUIRE(negative);REQUIRE(tensor_test::at(negative->view(),{0,0})==4);
    auto mask=tensor_test::make({3},{-inf,-inf,-inf}),nan_values=tensor_test::make({3,1},{nan,nan,nan}),nan_query=tensor_test::make({1,1},{nan});AttentionOptions hidden;hidden.additive_mask=mask.view();auto all_hidden=scaled_dot_product_attention(nan_query.view(),special_keys.view(),nan_values.view(),hidden);REQUIRE(all_hidden);REQUIRE(tensor_test::at(all_hidden->view(),{0,0})==0);
    auto partial=tensor_test::make({3},{-inf,0,0}),finite_values=tensor_test::make({3,1},{nan,4,8});hidden.additive_mask=partial.view();auto excluded=scaled_dot_product_attention(q.view(),k.view(),finite_values.view(),hidden);REQUIRE(excluded);REQUIRE(tensor_test::at(excluded->view(),{0,0})==6);
    AttentionOptions causal;causal.causal=true;auto prefix=scaled_dot_product_attention(q.view(),k.view(),values.view(),causal);REQUIRE(prefix);REQUIRE(tensor_test::at(prefix->view(),{0,0})==2);causal.causal_offset=2;auto cached=scaled_dot_product_attention(q.view(),k.view(),values.view(),causal);REQUIRE(cached);REQUIRE(tensor_test::near(tensor_test::at(cached->view(),{0,0}),36));
    auto empty_keys=Tensor::allocate(DType::f32,{0,1}),empty_values=Tensor::allocate(DType::f32,{0,2});REQUIRE(empty_keys);REQUIRE(empty_values);auto no_keys=scaled_dot_product_attention(q.view(),empty_keys->view(),empty_values->view());REQUIRE(no_keys);REQUIRE(tensor_test::at(no_keys->view(),{0,1})==0);
    AttentionOptions budget;budget.max_bytes=4;REQUIRE(!scaled_dot_product_attention(q.view(),k.view(),values.view(),budget));auto two=tensor_test::make({2,1},{0,0});causal.causal_offset=std::numeric_limits<std::size_t>::max();REQUIRE(!scaled_dot_product_attention(two.view(),k.view(),values.view(),causal));

    const float hi=std::numeric_limits<float>::max();
    auto score_q=tensor_test::make({1,3},{1,1,1});
    auto score_k=tensor_test::make({2,3},{hi,1,-hi,0,0,0});
    auto score_v=tensor_test::make({2,1},{1,0});
    auto score_result=scaled_dot_product_attention(score_q.view(),score_k.view(),score_v.view());
    REQUIRE(score_result);
    REQUIRE(tensor_test::near(tensor_test::at(score_result->view(),{0,0}),static_cast<float>(1/(1+std::exp(-1/std::sqrt(3.0))))));
    auto residual_v=tensor_test::make({3,2},{hi,-hi,1,2,-hi,hi});
    auto residual=scaled_dot_product_attention(q.view(),k.view(),residual_v.view());
    REQUIRE(residual);
    REQUIRE(tensor_test::near(tensor_test::at(residual->view(),{0,0}),1.f/3));
    REQUIRE(tensor_test::near(tensor_test::at(residual->view(),{0,1}),2.f/3));
    // Real cache append of strided K/V, followed by causal attention using
    // active borrowed views. Retain exact output under source mutations.
    auto cache=KvCache::create(3,1,2,36);REQUIRE(cache);
    auto backing=tensor_test::make({2,3},{hi,1,-hi,-hi,2,hi});
    auto strided=transpose(backing.layout(),std::array<std::size_t,2>{1,0});REQUIRE(strided);
    REQUIRE(cache->append(k.view(),{*strided,backing.view().storage}));
    auto active_k=cache->keys(),active_v=cache->values();REQUIRE(active_k&&active_v);
    AttentionOptions cached_opts;cached_opts.causal=true;cached_opts.causal_offset=2;cached_opts.max_bytes=35;
    auto exact=scaled_dot_product_attention(q.view(),*active_k,*active_v,cached_opts);
    REQUIRE(exact);
    REQUIRE(tensor_test::near(tensor_test::at(exact->view(),{0,0}),1.f/3));
    REQUIRE(tensor_test::near(tensor_test::at(exact->view(),{0,1}),2.f/3));
    cached_opts.max_bytes=34;auto short_workspace=scaled_dot_product_attention(q.view(),*active_k,*active_v,cached_opts);
    REQUIRE(!short_workspace&&short_workspace.error().code==ErrorCode::allocation);
    cached_opts.max_bytes=35;
    auto hard=tensor_test::make({3},{-inf,0,-inf});cached_opts.additive_mask=hard.view();
    auto selected=scaled_dot_product_attention(q.view(),*active_k,*active_v,cached_opts);
    REQUIRE(selected&&tensor_test::at(selected->view(),{0,0})==1&&tensor_test::at(selected->view(),{0,1})==2);
    REQUIRE(exact->view().storage.data()!=active_v->storage.data());
    REQUIRE(write_f32(backing.view(),Shape{0,1},99));
    cache->reset();REQUIRE(cache->append(k.view(),{*strided,backing.view().storage}));
    REQUIRE(tensor_test::near(tensor_test::at(exact->view(),{0,0}),1.f/3));
    std::puts("instrumentation: actual strided KV-cache append and causal attention retain weighted residual, hard mask and output ownership");
}
