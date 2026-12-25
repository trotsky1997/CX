#pragma once

#include "tensor.hpp"

namespace cx::tensor {

// Fixed-capacity, owning F32 key/value storage. Views borrow the cache's
// allocations and remain valid until the owning allocation is destroyed or
// replaced by move-assignment. Moving preserves that allocation and transfers
// its active length; moved-from objects reject data operations until reassigned.
class KvCache {
    Tensor keys_;
    Tensor values_;
    std::size_t capacity_;
    std::size_t key_features_;
    std::size_t value_features_;
    std::size_t length_ = 0;
    std::size_t max_bytes_;

    KvCache(Tensor keys, Tensor values, std::size_t capacity,
            std::size_t key_features, std::size_t value_features, std::size_t max_bytes)
        : keys_(std::move(keys)), values_(std::move(values)), capacity_(capacity),
          key_features_(key_features), value_features_(value_features), max_bytes_(max_bytes) {}

public:
    KvCache(KvCache&&) noexcept;
    KvCache& operator=(KvCache&&) noexcept;
    KvCache(const KvCache&) = delete;
    KvCache& operator=(const KvCache&) = delete;

    static Result<KvCache> create(std::size_t capacity, std::size_t key_features,
                                  std::size_t value_features,
                                  std::size_t max_bytes = default_max_bytes);

    // Appends matching rank-2 batches. Failure leaves the active length intact.
    Result<void> append(TensorView keys, TensorView values);

    // Returned views cover only active rows and borrow fixed cache allocations.
    Result<TensorView> keys() const &;
    Result<TensorView> keys() const && = delete;
    Result<TensorView> values() const &;
    Result<TensorView> values() const && = delete;

    void reset() noexcept { length_ = 0; }
    std::size_t size() const noexcept { return length_; }
    std::size_t capacity() const noexcept { return capacity_; }
    std::size_t key_features() const noexcept { return key_features_; }
    std::size_t value_features() const noexcept { return value_features_; }
};

} // namespace cx::tensor
