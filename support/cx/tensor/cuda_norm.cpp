// SPDX-License-Identifier: Apache-2.0
#include "cuda_norm.hpp"
#include "cpu_detail.hpp"

#include <array>
#include <cmath>
#include <limits>

extern "C" int cx_tensor_cuda_norm_raw(const void*, void*, std::size_t,
    std::size_t, std::size_t, float, bool, char*, std::size_t);

namespace cx::tensor {
namespace {
Result<Tensor> normalize_cuda(TensorView input, std::size_t axis,
                              float epsilon, bool centered) {
    return detail::guard([&]() -> Result<Tensor> {
        if (auto r = detail::f32_view(input); !r) return std::unexpected(r.error());
        const auto& shape = input.layout.shape;
        if (axis >= shape.size())
            return detail::fail(ErrorCode::invalid_axis, "Normalization axis is outside rank");
        if (!std::isfinite(epsilon) || epsilon < 0)
            return detail::fail(ErrorCode::invalid_data, "Normalization epsilon must be finite and nonnegative");

        auto size = elements(shape);
        if (!size) return std::unexpected(size.error());
        if (*size > std::numeric_limits<std::size_t>::max() / sizeof(float))
            return detail::fail(ErrorCode::overflow, "CUDA normalization byte size overflow");
        auto output = Tensor::allocate(DType::f32, shape);
        if (!output || !*size) return output;

        const auto width = shape[axis];
        std::size_t inner = 1;
        // A nonempty tensor has no zero extents. Check each multiplication.
        for (std::size_t i = axis + 1; i < shape.size(); ++i) {
            if (inner > std::numeric_limits<std::size_t>::max() / shape[i])
                return detail::fail(ErrorCode::overflow, "CUDA normalization stride overflow");
            inner *= shape[i];
        }
        auto packed = pack(input);
        if (!packed) return std::unexpected(packed.error());
        std::array<char, 512> message{};
        if (cx_tensor_cuda_norm_raw(packed->view().storage.data(),
                output->view().storage.data(), *size / width, width, inner,
                epsilon, centered, message.data(), message.size()))
            return detail::fail(ErrorCode::device, message.data());
        return output;
    });
}
} // namespace

Result<Tensor> cuda_layer_norm(TensorView input, std::size_t axis, float epsilon) {
    return normalize_cuda(input, axis, epsilon, true);
}

Result<Tensor> cuda_rms_norm(TensorView input, std::size_t axis, float epsilon) {
    return normalize_cuda(input, axis, epsilon, false);
}

} // namespace cx::tensor
