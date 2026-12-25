// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/multihead_attention.hpp>
#include <limits>
#include <cmath>
#include <cstdio>
#include <stop_token>
using namespace cx::tensor;

int main() {
    auto q = tensor_test::make({1,4,2,1}, {0,0,0,0,0,0,0,0});
    auto k = tensor_test::make({1,2,2,1}, {0,0,0,0});
    auto v = tensor_test::make({1,2,2,2}, {2,4,6,8,10,12,14,16});
    auto grouped = multihead_attention(q.view(), k.view(), v.view());
    REQUIRE(grouped);
    REQUIRE(grouped->shape() == Shape({1,4,2,2}));
    for (std::size_t h = 0; h < 4; ++h)
        for (std::size_t r = 0; r < 2; ++r) {
            REQUIRE(tensor_test::at(grouped->view(), {0,h,r,0}) == (h < 2 ? 4 : 12));
            REQUIRE(tensor_test::at(grouped->view(), {0,h,r,1}) == (h < 2 ? 6 : 14));
        }
    MultiheadAttentionOptions causal;
    causal.causal = true;
    auto prefix = multihead_attention(q.view(), k.view(), v.view(), causal);
    REQUIRE(prefix);
    REQUIRE(tensor_test::at(prefix->view(), {0,2,0,0}) == 10);
    REQUIRE(tensor_test::at(prefix->view(), {0,2,1,0}) == 12);
    causal.causal_offset = 1;
    auto cached = multihead_attention(q.view(), k.view(), v.view(), causal);
    REQUIRE(cached);
    REQUIRE(tensor_test::at(cached->view(), {0,0,0,0}) == 4);

    const float inf = std::numeric_limits<float>::infinity();
    const float nan = std::numeric_limits<float>::quiet_NaN();
    auto mask = tensor_test::make({2}, {-inf,0});
    auto special = tensor_test::make({1,2,2,1}, {nan,6,nan,14});
    MultiheadAttentionOptions masked;
    masked.additive_mask = mask.view();
    auto selected = multihead_attention(q.view(), k.view(), special.view(), masked);
    REQUIRE(selected);
    REQUIRE(tensor_test::at(selected->view(), {0,0,0,0}) == 6);
    REQUIRE(tensor_test::at(selected->view(), {0,3,1,0}) == 14);
    auto hidden = tensor_test::make({1,1,1,2}, {-inf,-inf});
    masked.additive_mask = hidden.view();
    auto zeros = multihead_attention(q.view(), k.view(), special.view(), masked);
    REQUIRE(zeros);
    REQUIRE(tensor_test::at(zeros->view(), {0,0,0,0}) == 0);

    auto one = tensor_test::make({1,1,1,1}, {1});
    auto large = tensor_test::make({1,1,2,1}, {1000,1000});
    auto vals = tensor_test::make({1,1,2,1}, {2,6});
    auto stable = multihead_attention(one.view(), large.view(), vals.view());
    REQUIRE(stable);
    REQUIRE(tensor_test::at(stable->view(), {0,0,0,0}) == 4);
    auto infinite = tensor_test::make({1,1,2,1}, {inf,inf});
    auto shared = multihead_attention(one.view(), infinite.view(), vals.view());
    REQUIRE(shared);
    REQUIRE(tensor_test::at(shared->view(), {0,0,0,0}) == 4);

    auto empty_k = Tensor::allocate(DType::f32, {1,1,0,1});
    auto empty_v = Tensor::allocate(DType::f32, {1,1,0,2});
    REQUIRE(empty_k); REQUIRE(empty_v);
    auto empty = multihead_attention(one.view(), empty_k->view(), empty_v->view());
    REQUIRE(empty);
    REQUIRE(tensor_test::at(empty->view(), {0,0,0,1}) == 0);
    auto bad_heads = tensor_test::make({1,3,1,1}, {0,0,0});
    REQUIRE(!multihead_attention(bad_heads.view(), k.view(), v.view()));
    auto bad_mask = tensor_test::make({3}, {0,0,0});
    masked.additive_mask = bad_mask.view();
    REQUIRE(!multihead_attention(q.view(), k.view(), v.view(), masked));
    MultiheadAttentionOptions budget;
    budget.max_bytes = 4;
    REQUIRE(!multihead_attention(one.view(), large.view(), vals.view(), budget));
    // Exact total result + reusable row workspace for genuine multi-batch GQA.
    auto bq=tensor_test::make({2,2,1,1},{0,0,0,0});
    auto bk=tensor_test::make({2,1,2,1},{0,0,0,0});
    auto bv=tensor_test::make({2,1,2,1},{2,4,10,20});
    auto bm=tensor_test::make({2,1,1,2},{0,-inf,-inf,0});
    MultiheadAttentionOptions exact;
    exact.additive_mask=bm.view();
    constexpr std::size_t result_bytes=4*sizeof(float);
    constexpr std::size_t row_bytes=2*(sizeof(double)+sizeof(std::uint8_t));
    exact.max_bytes=result_bytes+row_bytes-1;
    auto insufficient=multihead_attention(bq.view(),bk.view(),bv.view(),exact);
    REQUIRE(!insufficient&&insufficient.error().code==ErrorCode::allocation);
    exact.max_bytes=result_bytes+row_bytes;
    auto grouped_batch=multihead_attention(bq.view(),bk.view(),bv.view(),exact);
    REQUIRE(grouped_batch&&grouped_batch->shape()==Shape({2,2,1,1}));
    REQUIRE(tensor_test::at(grouped_batch->view(),{0,0,0,0})==2);
    REQUIRE(tensor_test::at(grouped_batch->view(),{0,1,0,0})==2);
    REQUIRE(tensor_test::at(grouped_batch->view(),{1,0,0,0})==20);
    REQUIRE(tensor_test::at(grouped_batch->view(),{1,1,0,0})==20);
    REQUIRE(write_f32(bv.view(),Shape{1,0,1,0},999));
    REQUIRE(tensor_test::at(grouped_batch->view(),{1,1,0,0})==20);
    MultiheadAttentionOptions empty_budget;empty_budget.max_bytes=2*sizeof(float);
    auto empty_result=multihead_attention(one.view(),empty_k->view(),empty_v->view(),empty_budget);
    REQUIRE(empty_result&&tensor_test::at(empty_result->view(),{0,0,0,1})==0);
    --empty_budget.max_bytes;
    REQUIRE(!multihead_attention(one.view(),empty_k->view(),empty_v->view(),empty_budget));

    std::stop_source stop;
    stop.request_stop();
    MultiheadAttentionOptions cancelled;
    cancelled.stop_token = stop.get_token();
    auto interrupted = multihead_attention(one.view(), large.view(), vals.view(), cancelled);
    REQUIRE(!interrupted);
    REQUIRE(interrupted.error().code == ErrorCode::cancelled);

    // Borrow a transposed sequence/depth view using the layout's stride interface.
    auto backing = tensor_test::make({1,1,2,2}, {1,3,2,4});
    auto transposed = static_cast<const Tensor&>(backing).view();
    std::swap(transposed.layout.strides[2], transposed.layout.strides[3]);
    auto tq = tensor_test::make({1,1,1,2}, {0,0});
    auto strided = multihead_attention(tq.view(), transposed, transposed);
    REQUIRE(strided);
    REQUIRE(tensor_test::at(strided->view(), {0,0,0,0}) == 2);
    REQUIRE(tensor_test::at(strided->view(), {0,0,0,1}) == 3);

    // Grouped heads share three equal scores. Preserve small weighted value
    // through finite extreme cancellation; hard mask skips excluded values.
    auto rq=tensor_test::make({1,2,1,1},{0,0});
    auto rk=tensor_test::make({1,1,3,1},{0,0,0});
    const float extreme=std::numeric_limits<float>::max();
    auto rv=tensor_test::make({1,1,3,1},{extreme,1,-extreme});
    MultiheadAttentionOptions residual;
    residual.causal=true;residual.causal_offset=2;
    auto output=multihead_attention(rq.view(),rk.view(),rv.view(),residual);REQUIRE(output);
    for(std::size_t h=0;h<2;++h)REQUIRE(tensor_test::at(output->view(),{0,h,0,0})==1.0f/3);
    auto rm=tensor_test::make({3},{-inf,0,-inf});
    residual.additive_mask=rm.view();
    auto masked_residual=multihead_attention(rq.view(),rk.view(),rv.view(),residual);REQUIRE(masked_residual);
    for(std::size_t h=0;h<2;++h)REQUIRE(tensor_test::at(masked_residual->view(),{0,h,0,0})==1);
    REQUIRE(write_f32(rv.view(),Shape{0,0,1,0},99));
    REQUIRE(tensor_test::at(output->view(),{0,0,0,0})==1.0f/3);

    auto sq=tensor_test::make({1,2,1,3},{1,1,1,1,1,1});
    auto sk=tensor_test::make({1,1,2,3},{extreme,1,-extreme,0,0,0});
    auto sv=tensor_test::make({1,1,2,1},{1,0});
    const float p=static_cast<float>(1/(1+std::exp(-1/std::sqrt(3.0))));
    auto score=multihead_attention(sq.view(),sk.view(),sv.view());REQUIRE(score);
    for(std::size_t h=0;h<2;++h)REQUIRE(tensor_test::near(tensor_test::at(score->view(),{0,h,0,0}),p));

    // Actual combined multi-batch, multiple KV groups, per-query-head bias
    // broadcast across batches/queries, plus causal exclusion. Values have
    // real stride greater than the logical value-depth.
    auto cq=Tensor::zeros(DType::f32,{2,4,2,1});
    auto ck=Tensor::zeros(DType::f32,{2,2,2,1});
    auto cv=Tensor::zeros(DType::f32,{2,2,2,2});
    REQUIRE(cq&&ck&&cv);
    for(std::size_t b=0;b<2;++b)for(std::size_t h=0;h<2;++h)for(std::size_t t=0;t<2;++t) {
        REQUIRE(write_f32(cv->view(),Shape{b,h,t,0},static_cast<float>(100*b+10*h+1+2*t)));
        REQUIRE(write_f32(cv->view(),Shape{b,h,t,1},999));
    }
    TensorView cv_view=cv->view();cv_view.layout.shape[3]=1;
    auto head_mask=tensor_test::make({1,4,1,2},{0,-inf,0,std::log(3.f),-inf,0,0,0});
    MultiheadAttentionOptions combined;combined.causal=true;combined.additive_mask=head_mask.view();
    constexpr std::size_t combined_budget=2*4*2*sizeof(float)+2*(sizeof(double)+sizeof(std::uint8_t));
    combined.max_bytes=combined_budget-1;
    auto denied=multihead_attention(cq->view(),ck->view(),cv_view,combined);
    REQUIRE(!denied&&denied.error().code==ErrorCode::allocation);
    combined.max_bytes=combined_budget;
    auto both=multihead_attention(cq->view(),ck->view(),cv_view,combined);
    REQUIRE(both&&both->shape()==Shape({2,4,2,1}));
    for(std::size_t b=0;b<2;++b) {
        const float f=static_cast<float>(100*b+1),g=f+10;
        const float expected[4][2]{{f,f},{f,f+1.5f},{0,g+2},{g,g+1}};
        for(std::size_t h=0;h<4;++h)for(std::size_t t=0;t<2;++t)
            REQUIRE(tensor_test::near(tensor_test::at(both->view(),{b,h,t,0}),expected[h][t]));
    }
    REQUIRE(both->view().storage.data()!=cv_view.storage.data());
    REQUIRE(write_f32(cv->view(),Shape{1,1,1,0},999));
    REQUIRE(tensor_test::at(both->view(),{1,2,1,0})==113);
    combined.stop_token=stop.get_token();
    auto cancelled_both=multihead_attention(cq->view(),ck->view(),cv_view,combined);
    REQUIRE(!cancelled_both&&cancelled_both.error().code==ErrorCode::cancelled);
    std::puts("instrumentation: actual two-batch two-KV-group GQA with per-head finite/hard mask, causal exclusion, exact budget and owning output");
}
