// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/graph.hpp>
#include <cx/tensor/multihead_attention.hpp>
#include <array>
#include <cmath>
#include <limits>
#include <stop_token>
#include <utility>

using namespace cx::tensor;

namespace {
void compare(const Tensor& actual, const Tensor& expected) {
    REQUIRE(actual.dtype() == expected.dtype());
    REQUIRE(actual.shape() == expected.shape());
    auto count = elements(actual.shape());
    REQUIRE(count);
    for (std::size_t i = 0; i < *count; ++i) {
        auto index = index_from_linear(actual.shape(), i);
        auto a = read_f32(actual.view(), index);
        auto b = read_f32(expected.view(), index);
        REQUIRE(a); REQUIRE(b);
        if (std::isnan(*b)) REQUIRE(std::isnan(*a));
        else if (std::isinf(*b)) REQUIRE(*a == *b);
        else REQUIRE(std::abs(*a - *b) <= 1e-5f * (1.0f + std::abs(*b)));
    }
}

void check_case(Tensor& q, Tensor& k, Tensor& v, Tensor* mask,
                bool causal, std::size_t offset) {
    Graph graph;
    auto qi = graph.input(DType::f32, q.shape());
    auto ki = graph.input(DType::f32, k.shape());
    auto vi = graph.input(DType::f32, v.shape());
    REQUIRE(qi); REQUIRE(ki); REQUIRE(vi);
    std::vector<NodeId> inputs{*qi, *ki, *vi};
    std::vector<InputBinding> bindings{{*qi, std::as_const(q).view()},
                                       {*ki, std::as_const(k).view()},
                                       {*vi, std::as_const(v).view()}};
    MultiheadAttentionOptions direct_options;
    direct_options.causal = causal;
    direct_options.causal_offset = offset;
    if (mask) {
        auto mi = graph.input(DType::f32, mask->shape());
        REQUIRE(mi);
        inputs.push_back(*mi);
        bindings.push_back({*mi, std::as_const(*mask).view()});
        direct_options.additive_mask = std::as_const(*mask).view();
    }
    GraphParameters params;
    params.causal = causal;
    params.causal_offset = offset;
    auto attention = graph.operation(GraphOp::multihead_attention, inputs, params);
    REQUIRE(attention);
    const Shape expected_shape{q.shape()[0], q.shape()[1], q.shape()[2], v.shape()[3]};
    REQUIRE(graph.nodes()[*attention].shape == expected_shape);
    REQUIRE(graph.nodes()[*attention].dtype == DType::f32);
    const std::array<NodeId, 1> next_inputs{*attention};
    auto activated = graph.operation(GraphOp::relu, next_inputs);
    REQUIRE(activated);
    const std::array<NodeId, 3> outputs{*attention, *activated, *attention};
    auto actual = graph.execute(bindings, outputs);
    auto direct = multihead_attention(q.view(), k.view(), v.view(), direct_options);
    REQUIRE(actual); REQUIRE(direct);
    REQUIRE(actual->size() == 3);
    compare((*actual)[0], *direct);
    compare((*actual)[2], *direct);
    std::stop_source stop;
    stop.request_stop();
    auto cancelled = graph.execute(bindings, outputs, stop.get_token());
    REQUIRE(!cancelled);
    REQUIRE(cancelled.error().code == ErrorCode::cancelled);
}
}

int main() {
    auto q = tensor_test::make({1,4,2,2}, {1,0,0,1, 1,1,2,0, 0,1,1,0, 1,-1,0,2});
    auto k = tensor_test::make({1,2,3,2}, {1,0,0,1,1,1, 2,0,0,2,1,-1});
    auto v = tensor_test::make({1,2,3,3}, {1,2,3,4,5,6,7,8,9, 2,4,6,8,10,12,14,16,18});
    auto mask = tensor_test::make({2,3}, {0,-1,0,-2,0,0});
    check_case(q, k, v, nullptr, false, 0);
    check_case(q, k, v, &mask, false, 0);
    check_case(q, k, v, nullptr, true, 0);
    check_case(q, k, v, &mask, true, 1);
    auto scalar_mask = tensor_test::make({}, {0.5f});
    check_case(q, k, v, &scalar_mask, true, 2);
    const float neg_inf = -std::numeric_limits<float>::infinity();
    auto excluded = tensor_test::make({1,1,1,3}, {neg_inf,neg_inf,neg_inf});
    check_case(q, k, v, &excluded, false, 0);

    auto q2 = tensor_test::make({2,1,1,1}, {1,2});
    auto k2 = tensor_test::make({2,1,2,1}, {0,1,1,0});
    auto v2 = tensor_test::make({2,1,2,1}, {2,6,10,14});
    check_case(q2, k2, v2, nullptr, false, 0);
    auto empty_k = Tensor::allocate(DType::f32, {2,1,0,1});
    auto empty_v = Tensor::allocate(DType::f32, {2,1,0,2});
    REQUIRE(empty_k); REQUIRE(empty_v);
    check_case(q2, *empty_k, *empty_v, nullptr, false, 0);

    Graph graph;
    auto qi = graph.input(DType::f32, {1,4,2,2});
    auto ki = graph.input(DType::f32, {1,2,3,2});
    auto vi = graph.input(DType::f32, {1,2,3,3});
    auto bad_heads = graph.input(DType::f32, {1,3,2,2});
    auto bad_depth = graph.input(DType::f32, {1,2,3,4});
    auto bad_batch = graph.input(DType::f32, {2,2,3,3});
    auto bad_keys = graph.input(DType::f32, {1,2,4,3});
    auto bad_mask = graph.input(DType::f32, {4});
    auto bad_rank = graph.input(DType::f32, {2,2});
    auto bad_dtype = graph.input(DType::i32, {3});
    auto zero_depth = graph.input(DType::f32, {1,4,2,0});
    REQUIRE(qi); REQUIRE(ki); REQUIRE(vi); REQUIRE(bad_heads); REQUIRE(bad_depth);
    REQUIRE(bad_batch); REQUIRE(bad_keys); REQUIRE(bad_mask); REQUIRE(bad_rank);
    REQUIRE(bad_dtype); REQUIRE(zero_depth);
    const std::array<NodeId, 2> short_inputs{*qi,*ki};
    const std::array<NodeId, 5> long_inputs{*qi,*ki,*vi,*bad_mask,*bad_mask};
    const std::array<NodeId, 3> heads_inputs{*bad_heads,*ki,*vi};
    const std::array<NodeId, 3> depth_inputs{*qi,*bad_depth,*vi};
    const std::array<NodeId, 3> batch_inputs{*qi,*ki,*bad_batch};
    const std::array<NodeId, 3> keys_inputs{*qi,*ki,*bad_keys};
    const std::array<NodeId, 3> rank_inputs{*bad_rank,*ki,*vi};
    const std::array<NodeId, 3> zero_inputs{*zero_depth,*ki,*vi};
    const std::array<NodeId, 4> mask_inputs{*qi,*ki,*vi,*bad_mask};
    const std::array<NodeId, 4> dtype_inputs{*qi,*ki,*vi,*bad_dtype};
    const std::array<NodeId, 3> forward_inputs{*qi,*ki,999999};
    REQUIRE(!graph.operation(GraphOp::multihead_attention, short_inputs));
    REQUIRE(!graph.operation(GraphOp::multihead_attention, long_inputs));
    REQUIRE(!graph.operation(GraphOp::multihead_attention, heads_inputs));
    REQUIRE(!graph.operation(GraphOp::multihead_attention, depth_inputs));
    REQUIRE(!graph.operation(GraphOp::multihead_attention, batch_inputs));
    REQUIRE(!graph.operation(GraphOp::multihead_attention, keys_inputs));
    REQUIRE(!graph.operation(GraphOp::multihead_attention, rank_inputs));
    REQUIRE(!graph.operation(GraphOp::multihead_attention, zero_inputs));
    REQUIRE(!graph.operation(GraphOp::multihead_attention, mask_inputs));
    REQUIRE(!graph.operation(GraphOp::multihead_attention, dtype_inputs));
    REQUIRE(!graph.operation(GraphOp::multihead_attention, forward_inputs));
    GraphParameters overflow;
    overflow.causal = true;
    overflow.causal_offset = std::numeric_limits<std::size_t>::max();
    const std::array<NodeId, 3> valid_inputs{*qi,*ki,*vi};
    auto invalid_offset = graph.operation(GraphOp::multihead_attention, valid_inputs, overflow);
    REQUIRE(!invalid_offset);
    REQUIRE(invalid_offset.error().code == ErrorCode::overflow);

    // Actual ordinary Graph path with two query heads sharing one KV head.
    {
    Graph residual;
    auto rq=residual.input(DType::f32,{1,2,1,1});
    auto rk=residual.input(DType::f32,{1,1,3,1});
    auto rv=residual.input(DType::f32,{1,1,3,1});
    auto rm=residual.input(DType::f32,{3});
    REQUIRE(rq&&rk&&rv&&rm);
    GraphParameters params;params.causal=true;params.causal_offset=2;
    auto plain=residual.operation(GraphOp::multihead_attention,std::array{*rq,*rk,*rv},params);
    auto blocked=residual.operation(GraphOp::multihead_attention,std::array{*rq,*rk,*rv,*rm},params);
    REQUIRE(plain&&blocked);
    auto qv=tensor_test::make({1,2,1,1},{0,0});
    auto kv=tensor_test::make({1,1,3,1},{0,0,0});
    const auto huge=std::numeric_limits<float>::max();
    auto vv=tensor_test::make({1,1,3,1},{huge,1,-huge});
    auto mv=tensor_test::make({3},{neg_inf,0,neg_inf});
    const std::array bindings{InputBinding{*rq,qv.view()},InputBinding{*rk,kv.view()},
        InputBinding{*rv,vv.view()},InputBinding{*rm,mv.view()}};
    auto real=residual.execute(bindings,std::array{*plain,*blocked,*plain});REQUIRE(real);
    for(std::size_t h=0;h<2;++h){
        REQUIRE(tensor_test::at((*real)[0].view(),{0,h,0,0})==1.0f/3);
        REQUIRE(tensor_test::at((*real)[1].view(),{0,h,0,0})==1);
    }
    REQUIRE(write_f32(vv.view(),Shape{0,0,1,0},99));
    REQUIRE(write_f32((*real)[0].view(),Shape{0,0,0,0},77));
    REQUIRE(tensor_test::at((*real)[2].view(),{0,0,0,0})==1.0f/3);
    }
}
