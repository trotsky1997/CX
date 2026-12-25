// SPDX-License-Identifier: Apache-2.0
#include "multihead_kv_cache.hpp"
#include "cpu_detail.hpp"
#include <array>
#include <limits>
#include <utility>

namespace cx::tensor {

MultiheadKvCache::MultiheadKvCache(MultiheadKvCache&& other) noexcept
    : keys_(std::move(other.keys_)), values_(std::move(other.values_)),
      batch_(std::exchange(other.batch_,0)), kv_heads_(std::exchange(other.kv_heads_,0)),
      capacity_(std::exchange(other.capacity_,0)), key_depth_(std::exchange(other.key_depth_,0)),
      value_depth_(std::exchange(other.value_depth_,0)), length_(std::exchange(other.length_,0)),
      max_bytes_(std::exchange(other.max_bytes_,0)) {}

MultiheadKvCache& MultiheadKvCache::operator=(MultiheadKvCache&& other) noexcept {
    if(this == &other) return *this;
    keys_=std::move(other.keys_);values_=std::move(other.values_);
    batch_=std::exchange(other.batch_,0);kv_heads_=std::exchange(other.kv_heads_,0);
    capacity_=std::exchange(other.capacity_,0);key_depth_=std::exchange(other.key_depth_,0);
    value_depth_=std::exchange(other.value_depth_,0);length_=std::exchange(other.length_,0);
    max_bytes_=std::exchange(other.max_bytes_,0);
    return *this;
}


Result<MultiheadKvCache> MultiheadKvCache::create(
    std::size_t batch, std::size_t kv_heads, std::size_t capacity,
    std::size_t key_depth, std::size_t value_depth, std::size_t max_bytes) {
    return detail::guard([&]() -> Result<MultiheadKvCache> {
        if (!kv_heads || !key_depth || !value_depth)
            return detail::fail(ErrorCode::invalid_shape,
                                "Multihead KV cache heads and depths must be positive");
        auto key_layout = contiguous_layout(DType::f32,
            {batch, kv_heads, capacity, key_depth});
        auto value_layout = contiguous_layout(DType::f32,
            {batch, kv_heads, capacity, value_depth});
        if (!key_layout) return std::unexpected(key_layout.error());
        if (!value_layout) return std::unexpected(value_layout.error());
        auto key_bytes = required_bytes(*key_layout);
        auto value_bytes = required_bytes(*value_layout);
        if (!key_bytes) return std::unexpected(key_bytes.error());
        if (!value_bytes) return std::unexpected(value_bytes.error());
        if (*key_bytes > max_bytes || *value_bytes > max_bytes - *key_bytes)
            return detail::fail(ErrorCode::allocation,
                                "Multihead KV cache exceeds its aggregate byte budget");

        auto keys = Tensor::zeros(DType::f32,
            {batch, kv_heads, capacity, key_depth}, max_bytes);
        if (!keys) return std::unexpected(keys.error());
        auto values = Tensor::zeros(DType::f32,
            {batch, kv_heads, capacity, value_depth}, max_bytes - *key_bytes);
        if (!values) return std::unexpected(values.error());
        return MultiheadKvCache(std::move(*keys), std::move(*values), batch,
                                kv_heads, capacity, key_depth, value_depth,
                                max_bytes);
    });
}

Result<void> MultiheadKvCache::append(TensorView keys, TensorView values) {
    return detail::guard([&]() -> Result<void> {
        if (!kv_heads_) return detail::fail(ErrorCode::invalid_data, "Multihead KV cache was moved from");
        if (auto status = detail::f32_view(keys); !status)
            return std::unexpected(status.error());
        if (auto status = detail::f32_view(values); !status)
            return std::unexpected(status.error());
        if (keys.layout.shape.size() != 4 || values.layout.shape.size() != 4)
            return detail::fail(ErrorCode::invalid_shape,
                                "Multihead KV append inputs must have rank four");
        const auto tokens = keys.layout.shape[2];
        if (keys.layout.shape[0] != batch_ || values.layout.shape[0] != batch_ ||
            keys.layout.shape[1] != kv_heads_ || values.layout.shape[1] != kv_heads_ ||
            values.layout.shape[2] != tokens ||
            keys.layout.shape[3] != key_depth_ || values.layout.shape[3] != value_depth_)
            return detail::fail(ErrorCode::incompatible_shape,
                                "Multihead KV append dimensions differ from cache");
        if (length_ > capacity_ || tokens > capacity_ - length_)
            return detail::fail(ErrorCode::bounds,
                                "Multihead KV append exceeds cache capacity");

        // Pack both inputs before writing so malformed layouts or allocation
        // failures cannot leave a partially published append.
        auto packed_keys = pack(keys, max_bytes_);
        if (!packed_keys) return std::unexpected(packed_keys.error());
        auto packed_values = pack(values, max_bytes_);
        if (!packed_values) return std::unexpected(packed_values.error());
        auto key_dst = keys_.view();
        auto value_dst = values_.view();
        for (std::size_t b = 0; b < batch_; ++b)
            for (std::size_t h = 0; h < kv_heads_; ++h)
                for (std::size_t t = 0; t < tokens; ++t) {
                    if (tokens && length_ > std::numeric_limits<std::size_t>::max() - t)
                        return detail::fail(ErrorCode::overflow,
                                            "Multihead KV append position overflows");
                    const auto destination_token = length_ + t;
                    for (std::size_t d = 0; d < key_depth_; ++d) {
                        auto item = read_f32(packed_keys->view(), Shape{b, h, t, d});
                        if (!item) return std::unexpected(item.error());
                        auto written = write_f32(key_dst,
                            Shape{b, h, destination_token, d}, *item);
                        if (!written) return std::unexpected(written.error());
                    }
                    for (std::size_t d = 0; d < value_depth_; ++d) {
                        auto item = read_f32(packed_values->view(), Shape{b, h, t, d});
                        if (!item) return std::unexpected(item.error());
                        auto written = write_f32(value_dst,
                            Shape{b, h, destination_token, d}, *item);
                        if (!written) return std::unexpected(written.error());
                    }
                }
        length_ += tokens;
        return {};
    });
}

namespace {
Result<TensorView> active_view(const Tensor& tensor, std::size_t length) {
    auto layout = slice(tensor.layout(), 2, 0, length);
    if (!layout) return std::unexpected(layout.error());
    auto extent = required_bytes(*layout);
    if (!extent) return std::unexpected(extent.error());
    auto backing = tensor.view();
    if (*extent > backing.storage.size())
        return detail::fail(ErrorCode::bounds,
                            "Active multihead KV view exceeds live storage");
    return TensorView{std::move(*layout), backing.storage.first(*extent)};
}
} // namespace

Result<TensorView> MultiheadKvCache::keys() const & {
    return detail::guard([&]() -> Result<TensorView> {
        if (!kv_heads_) return detail::fail(ErrorCode::invalid_data, "Multihead KV cache was moved from");
        return active_view(keys_, length_);
    });
}

Result<TensorView> MultiheadKvCache::values() const & {
    return detail::guard([&]() -> Result<TensorView> {
        if (!kv_heads_) return detail::fail(ErrorCode::invalid_data, "Multihead KV cache was moved from");
        return active_view(values_, length_);
    });
}

Result<Tensor> MultiheadKvCache::attend(
    TensorView query, MultiheadAttentionOptions options) const {
    return detail::guard([&]() -> Result<Tensor> {
        auto key_view = keys();
        if (!key_view) return std::unexpected(key_view.error());
        auto value_view = values();
        if (!value_view) return std::unexpected(value_view.error());
        return multihead_attention(query, *key_view, *value_view, options);
    });
}

} // namespace cx::tensor
