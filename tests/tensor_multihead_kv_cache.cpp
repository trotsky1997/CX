// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/multihead_kv_cache.hpp>
#include <stop_token>
#include <utility>
using namespace cx::tensor;

int main() {
    auto cache = MultiheadKvCache::create(1, 2, 4, 1, 1, 64);
    REQUIRE(cache);
    REQUIRE(cache->size() == 0);
    auto empty_keys = cache->keys();
    REQUIRE(empty_keys);
    REQUIRE(empty_keys->layout.shape == Shape({1, 2, 0, 1}));
    REQUIRE(empty_keys->storage.empty());

    auto k1 = tensor_test::make({1, 2, 2, 1}, {1, 3, 5, 7});
    auto v1 = tensor_test::make({1, 2, 2, 1}, {10, 30, 50, 70});
    REQUIRE(cache->append(k1.view(), v1.view()));
    REQUIRE(cache->size() == 2);
    auto first_keys = cache->keys();
    auto first_values = cache->values();
    REQUIRE(first_keys); REQUIRE(first_values);
    REQUIRE(first_keys->layout.shape == Shape({1, 2, 2, 1}));
    REQUIRE(tensor_test::at(*first_keys, {0, 1, 1, 0}) == 7);

    // Arbitrary supported input strides: swap the batch and KV-head strides
    // for a one-batch tensor, then append that logical layout.
    auto k2 = tensor_test::make({1, 2, 1, 1}, {9, 11});
    auto v2 = tensor_test::make({1, 2, 1, 1}, {90, 110});
    auto strided_k = k2.view();
    auto strided_v = v2.view();
    std::swap(strided_k.layout.strides[1], strided_k.layout.strides[2]);
    std::swap(strided_v.layout.strides[1], strided_v.layout.strides[2]);
    REQUIRE(cache->append(strided_k, strided_v));
    REQUIRE(cache->size() == 3);
    auto all_keys = cache->keys();
    REQUIRE(all_keys);
    REQUIRE(tensor_test::at(*all_keys, {0, 0, 2, 0}) == 9);
    REQUIRE(tensor_test::at(*all_keys, {0, 1, 2, 0}) == 11);

    // Grouped query heads share the two KV heads. Explicit causal offset makes
    // query row zero see cached token positions through position two.
    auto query = tensor_test::make({1, 4, 1, 1}, {0, 0, 0, 0});
    MultiheadAttentionOptions options;
    options.causal = true;
    options.causal_offset = 2;
    auto attended = cache->attend(query.view(), options);
    REQUIRE(attended);
    REQUIRE(attended->shape() == Shape({1, 4, 1, 1}));
    REQUIRE(tensor_test::at(attended->view(), {0, 0, 0, 0}) == (10 + 30 + 90) / 3.0f);
    REQUIRE(tensor_test::at(attended->view(), {0, 2, 0, 0}) == (50 + 70 + 110) / 3.0f);

    auto extra_k = tensor_test::make({1, 2, 2, 1}, {13, 15, 17, 19});
    auto extra_v = tensor_test::make({1, 2, 2, 1}, {130, 150, 170, 190});
    REQUIRE(!cache->append(extra_k.view(), extra_v.view()));
    REQUIRE(cache->size() == 3);
    auto malformed = extra_k.view();
    malformed.storage = {};
    REQUIRE(!cache->append(malformed, extra_v.view()));
    REQUIRE(cache->size() == 3);

    REQUIRE(!MultiheadKvCache::create(1, 2, 4, 1, 1, 63));
    auto empty_batch = MultiheadKvCache::create(0, 2, 4, 1, 1, 1);
    REQUIRE(empty_batch);
    auto empty_batch_keys = empty_batch->keys();
    REQUIRE(empty_batch_keys);
    REQUIRE(empty_batch_keys->layout.shape == Shape({0, 2, 0, 1}));

    std::stop_source stop;
    stop.request_stop();
    options.stop_token = stop.get_token();
    auto cancelled = cache->attend(query.view(), options);
    REQUIRE(!cancelled);
    REQUIRE(cancelled.error().code == ErrorCode::cancelled);
    REQUIRE(cache->size() == 3);

    cache->reset();
    REQUIRE(cache->size() == 0);
    auto fresh_keys = tensor_test::make({1, 2, 1, 1}, {21, 23});
    auto fresh_values = tensor_test::make({1, 2, 1, 1}, {210, 230});
    REQUIRE(cache->append(fresh_keys.view(), fresh_values.view()));
    REQUIRE(cache->size() == 1);
    auto moved = std::move(*cache);
    auto moved_values = moved.values();
    REQUIRE(moved_values);
    REQUIRE(tensor_test::at(*moved_values, {0, 1, 0, 0}) == 230);
    // Real moved-from ownership probes: no stale length/capacity or views.
    REQUIRE(cache->size()==0&&cache->capacity()==0&&cache->kv_heads()==0);
    auto gone=cache->values();REQUIRE(!gone&&gone.error().code==ErrorCode::invalid_data);
    REQUIRE(!cache->keys()&&!cache->append(fresh_keys.view(),fresh_values.view()));
    REQUIRE(!cache->attend(query.view()));
    // Append using the real active views as aliased borrowed sources.
    auto active_k=moved.keys(),active_v=moved.values();
    REQUIRE(active_k&&active_v&&moved.append(*active_k,*active_v));
    REQUIRE(moved.size()==2);
    auto repeated=moved.values();REQUIRE(repeated);
    REQUIRE(tensor_test::at(*repeated,{0,1,1,0})==230);
    *cache=std::move(moved);
    REQUIRE(moved.size()==0&&moved.capacity()==0&&!moved.keys());
    REQUIRE(cache->size()==2&&cache->capacity()==4);
    *cache=std::move(*cache);
    REQUIRE(cache->size()==2&&cache->capacity()==4);
    auto own=cache->values();REQUIRE(own);
    REQUIRE(tensor_test::at(*own,{0,1,1,0})==230);
    REQUIRE(write_f32(fresh_values.view(),Shape{0,1,0,0},999));
    REQUIRE(tensor_test::at(*own,{0,1,0,0})==230);
}
