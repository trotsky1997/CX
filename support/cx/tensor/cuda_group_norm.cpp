// SPDX-License-Identifier: Apache-2.0
#include "cuda_group_norm.hpp"
#include "cpu_detail.hpp"

#include <array>
#include <cmath>
#include <cstring>
#include <limits>

extern "C" int cx_tensor_cuda_group_norm_raw(const void*, const void*, const void*,
    void*, std::size_t, std::size_t, std::size_t, std::size_t, float,
    char*, std::size_t);

namespace cx::tensor {
namespace {

// Read packed storage without assuming float alignment of its byte buffer.
bool all_finite(const TensorView& view, std::size_t count) {
    const auto* bytes = reinterpret_cast<const unsigned char*>(view.storage.data());
    for (std::size_t i = 0; i < count; ++i) {
        float value;
        std::memcpy(&value, bytes + i * sizeof(float), sizeof(value));
        if (!std::isfinite(value)) return false;
    }
    return true;
}

} // namespace

Result<Tensor> cuda_group_norm(TensorView input, std::size_t groups,
                               TensorView scale, TensorView bias, float epsilon) {
    return detail::guard([&]() -> Result<Tensor> {
        if (auto r = detail::f32_view(input); !r) return std::unexpected(r.error());
        if (auto r = detail::f32_view(scale); !r) return std::unexpected(r.error());
        if (auto r = detail::f32_view(bias); !r) return std::unexpected(r.error());

        const auto& shape = input.layout.shape;
        if (shape.size() != 4)
            return detail::fail(ErrorCode::invalid_data, "CUDA group normalization requires rank-four NCHW input");
        const auto n = shape[0];
        const auto c = shape[1];
        const auto h = shape[2];
        const auto w = shape[3];
        if (!c || !groups || c % groups)
            return detail::fail(ErrorCode::invalid_data, "Group count must be positive and divide a positive channel count");
        if (scale.layout.shape.size() != 1 || scale.layout.shape[0] != c ||
            bias.layout.shape.size() != 1 || bias.layout.shape[0] != c)
            return detail::fail(ErrorCode::invalid_data, "Scale and bias must be F32 vectors of length C");
        if (!std::isfinite(epsilon) || epsilon < 0)
            return detail::fail(ErrorCode::invalid_data, "Normalization epsilon must be finite and nonnegative");

        auto size = elements(shape);
        if (!size) return std::unexpected(size.error());
        constexpr auto limit = std::numeric_limits<std::size_t>::max() / sizeof(float);
        if (*size > limit || c > limit)
            return detail::fail(ErrorCode::overflow, "CUDA group normalization byte size overflow");

        auto packed_scale = pack(scale);
        if (!packed_scale) return std::unexpected(packed_scale.error());
        auto packed_bias = pack(bias);
        if (!packed_bias) return std::unexpected(packed_bias.error());
        if (!all_finite(packed_scale->view(), c) || !all_finite(packed_bias->view(), c))
            return detail::fail(ErrorCode::invalid_data, "Scale and bias must contain finite values");

        auto output = Tensor::allocate(DType::f32, shape);
        if (!output || !*size) return output;

        // Nonempty shapes have positive extents. Check the spatial product
        // independently before passing dimensions across the C boundary.
        if (h > limit / w)
            return detail::fail(ErrorCode::overflow, "CUDA group normalization spatial size overflow");
        auto packed = pack(input);
        if (!packed) return std::unexpected(packed.error());
        if (!all_finite(packed->view(), *size))
            return detail::fail(ErrorCode::invalid_data, "Group normalization input must contain finite values");

        std::array<char, 512> message{};
        const int status = cx_tensor_cuda_group_norm_raw(
            packed->view().storage.data(), packed_scale->view().storage.data(),
            packed_bias->view().storage.data(), output->view().storage.data(),
            n, c, h * w, groups, epsilon, message.data(), message.size());
        if (status == 2) return detail::fail(ErrorCode::invalid_data, message.data());
        if (status) return detail::fail(ErrorCode::device, message.data());
        return output;
    });
}

} // namespace cx::tensor
