// SPDX-License-Identifier: Apache-2.0
#include "cuda_attention.hpp"
#include "cuda_device_access.hpp"
#include "cpu_detail.hpp"
#include <limits>

namespace cx::tensor {
namespace {
std::size_t batches(const Shape& shape) {
    return shape.size() == 3 ? shape[0] : 1;
}
std::size_t rows(const Shape& shape) {
    return shape[shape.size() - 2];
}
}
Result<CudaTensor> cuda_scaled_dot_product_attention(const CudaTensor& q,
    const CudaTensor& k, const CudaTensor& v, const CudaTensor* mask,
    bool causal, std::size_t offset, std::size_t max_bytes) {
    for (const auto* tensor : {&q, &k, &v}) {
        if (!tensor->valid() || tensor->device() != q.device())
            return detail::fail(ErrorCode::device, "Attention inputs must share a CUDA device");
        if (tensor->dtype() != DType::f32)
            return detail::fail(ErrorCode::dtype, "CUDA attention requires F32");
        if (tensor->shape().size() < 2 || tensor->shape().size() > 3)
            return detail::fail(ErrorCode::invalid_shape, "Attention inputs require rank two or three");
    }
    CudaAttentionShape shape{batches(q.shape()), rows(q.shape()), rows(k.shape()),
        q.shape().back(), v.shape().back(), 0, 0, 0, offset, causal};
    if (!shape.features || batches(k.shape()) != shape.batches ||
        batches(v.shape()) != shape.batches || k.shape().back() != shape.features ||
        rows(v.shape()) != shape.keys)
        return detail::fail(ErrorCode::incompatible_shape, "Attention dimensions differ");
    if (causal && shape.queries &&
        offset > std::numeric_limits<std::size_t>::max() - (shape.queries - 1))
        return detail::fail(ErrorCode::overflow, "Attention causal query position overflows");
    if (mask) {
        if (!mask->valid() || mask->device() != q.device())
            return detail::fail(ErrorCode::device, "Attention mask must share the CUDA device");
        if (mask->dtype() != DType::f32)
            return detail::fail(ErrorCode::dtype, "Attention mask requires F32");
        const Shape scores{shape.batches, shape.queries, shape.keys};
        auto broadcast = broadcast_shape(scores, mask->shape());
        if (!broadcast || *broadcast != scores)
            return detail::fail(ErrorCode::incompatible_shape, "Attention mask does not broadcast");
        std::size_t* strides[] = {&shape.mask_batch_stride, &shape.mask_query_stride,
            &shape.mask_key_stride};
        const auto& layout = mask->layout();
        const auto rank = layout.shape.size();
        for (std::size_t i = 0; i < rank; ++i)
            if (layout.shape[i] != 1) *strides[3 - rank + i] = layout.strides[i] / sizeof(float);
    }
    Shape out_shape = q.shape().size() == 3 ? Shape{shape.batches, shape.queries, shape.outputs}
                                             : Shape{shape.queries, shape.outputs};
    auto count = elements(out_shape);
    if (!count) return std::unexpected(count.error());
    auto output = CudaTensor::allocate(DType::f32, std::move(out_shape), q.device(), max_bytes);
    if (!output) return std::unexpected(output.error());
    char message[256]{};
    const auto data = [](const CudaTensor& t) {
        return static_cast<const float*>(CudaDeviceAccess::data(t));
    };
    if (cuda_attention_device_f32(data(q), data(k), data(v), mask ? data(*mask) : nullptr,
        static_cast<float*>(CudaDeviceAccess::data(*output)), shape, *count,
        q.device(), message, sizeof(message)))
        return detail::fail(ErrorCode::device, message);
    return std::move(*output);
}

Result<Tensor> cuda_scaled_dot_product_attention(TensorView q, TensorView k,
    TensorView v, AttentionOptions options, int device) {
    auto query = CudaTensor::from_view(q, device, options.max_bytes);
    if (!query) return std::unexpected(query.error());
    auto key = CudaTensor::from_view(k, device, options.max_bytes);
    if (!key) return std::unexpected(key.error());
    auto value = CudaTensor::from_view(v, device, options.max_bytes);
    if (!value) return std::unexpected(value.error());
    std::optional<CudaTensor> mask;
    if (options.additive_mask) {
        auto uploaded = CudaTensor::from_view(*options.additive_mask, device, options.max_bytes);
        if (!uploaded) return std::unexpected(uploaded.error());
        mask.emplace(std::move(*uploaded));
    }
    auto output = cuda_scaled_dot_product_attention(*query, *key, *value,
        mask ? &*mask : nullptr, options.causal, options.causal_offset, options.max_bytes);
    if (!output) return std::unexpected(output.error());
    return output->download(options.max_bytes);
}
} // namespace cx::tensor
