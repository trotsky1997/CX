// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "multihead_attention.hpp"

namespace cx::tensor {

// Fixed-capacity, owning F32 key/value storage with shapes
// [batch, kv_heads, capacity, key_depth/value_depth]. Views borrow the cache's
// allocations and remain valid until the owning allocation is destroyed or
// replaced by move-assignment. Moving transfers the live allocation. The
// moved-from cache reports zero size/capacity and rejects data operations
// until it is assigned a new cache.
class MultiheadKvCache {
    Tensor keys_;
    Tensor values_;
    std::size_t batch_ = 0;
    std::size_t kv_heads_ = 0;
    std::size_t capacity_ = 0;
    std::size_t key_depth_ = 0;
    std::size_t value_depth_ = 0;
    std::size_t length_ = 0;
    std::size_t max_bytes_ = default_max_bytes;

    MultiheadKvCache(Tensor keys, Tensor values, std::size_t batch,
                     std::size_t kv_heads, std::size_t capacity,
                     std::size_t key_depth, std::size_t value_depth,
                     std::size_t max_bytes)
        : keys_(std::move(keys)), values_(std::move(values)), batch_(batch),
          kv_heads_(kv_heads), capacity_(capacity), key_depth_(key_depth),
          value_depth_(value_depth), max_bytes_(max_bytes) {}

public:
    MultiheadKvCache(MultiheadKvCache&&) noexcept;
    MultiheadKvCache& operator=(MultiheadKvCache&&) noexcept;
    MultiheadKvCache(const MultiheadKvCache&) = delete;
    MultiheadKvCache& operator=(const MultiheadKvCache&) = delete;

    static Result<MultiheadKvCache> create(
        std::size_t batch, std::size_t kv_heads, std::size_t capacity,
        std::size_t key_depth, std::size_t value_depth,
        std::size_t max_bytes = default_max_bytes);

    // Appends matching rank-four [batch, kv_heads, tokens, depth] F32 tensors.
    // Inputs may have arbitrary valid byte strides. Failure leaves length intact.
    Result<void> append(TensorView keys, TensorView values);

    // Views cover only active tokens and borrow the cache's fixed allocations.
    Result<TensorView> keys() const &;
    Result<TensorView> keys() const && = delete;
    Result<TensorView> values() const &;
    Result<TensorView> values() const && = delete;

    // Attends against active cached tokens. Caller chooses causal_offset to
    // express the absolute position of query row zero in the key sequence.
    Result<Tensor> attend(TensorView query,
                          MultiheadAttentionOptions options = {}) const;

    void reset() noexcept { length_ = 0; }
    std::size_t size() const noexcept { return length_; }
    std::size_t capacity() const noexcept { return capacity_; }
    std::size_t batch() const noexcept { return batch_; }
    std::size_t kv_heads() const noexcept { return kv_heads_; }
    std::size_t key_depth() const noexcept { return key_depth_; }
    std::size_t value_depth() const noexcept { return value_depth_; }
};

} // namespace cx::tensor
