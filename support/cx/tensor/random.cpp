// SPDX-License-Identifier: Apache-2.0
#include "random.hpp"
#include "cpu_detail.hpp"
#include <cmath>
#include <cstring>
#include <limits>

namespace cx::tensor {
namespace {

Result<void> probability_status(float p) {
    if (!std::isfinite(p) || p < 0.0f || p >= 1.0f)
        return detail::fail(ErrorCode::unsupported, "Dropout probability must be finite and in [0, 1)");
    return {};
}

void write_mask(MutableTensorView view, std::size_t i, std::uint8_t value) {
    // The destination is a newly allocated contiguous u8 tensor.
    std::memcpy(view.storage.data() + i, &value, sizeof(value));
}

} // namespace

Result<Tensor> uniform(Shape shape, float low, float high, RandomGenerator& rng) {
    return detail::guard([&]() -> Result<Tensor> {
        if (!std::isfinite(low) || !std::isfinite(high) || !(low < high))
            return detail::fail(ErrorCode::unsupported, "Uniform requires finite low < high");
        auto output = Tensor::allocate(DType::f32, std::move(shape));
        if (!output) return std::unexpected(output.error());
        auto count = elements(output->shape());
        if (!count) return std::unexpected(count.error());
        auto dest = output->view();
        const double width = static_cast<double>(high) - static_cast<double>(low);
        const float upper = std::nextafter(high, low);
        for (std::size_t i = 0; i < *count; ++i) {
            const double u = rng.uniform01();
            float value = static_cast<float>(static_cast<double>(low) + width * u);
            if (value >= high) value = upper;
            auto written = detail::linear(dest, i, value);
            if (!written) return std::unexpected(written.error());
        }
        return std::move(*output);
    });
}

Result<Tensor> normal(Shape shape, float mean, float stddev, RandomGenerator& rng) {
    return detail::guard([&]() -> Result<Tensor> {
        if (!std::isfinite(mean) || !std::isfinite(stddev) || stddev < 0.0f)
            return detail::fail(ErrorCode::unsupported, "Normal requires finite mean and finite nonnegative standard deviation");
        auto output = Tensor::allocate(DType::f32, std::move(shape));
        if (!output) return std::unexpected(output.error());
        auto count = elements(output->shape());
        if (!count) return std::unexpected(count.error());
        auto dest = output->view();
        constexpr double tau = 6.283185307179586476925286766559;
        constexpr double unit = 0x1p-32;
        constexpr double limit = std::numeric_limits<float>::max();
        // Keep the caller's stream unchanged if a late sample cannot be represented.
        auto pending_rng = rng;
        for (std::size_t i = 0; i < *count; ++i) {
            float value = mean;
            if (stddev != 0.0f) {
                // Both uniforms are strictly inside (0, 1).
                const double u1 = (static_cast<double>(pending_rng.next_u32()) + 0.5) * unit;
                const double u2 = (static_cast<double>(pending_rng.next_u32()) + 0.5) * unit;
                const double z = std::sqrt(-2.0 * std::log(u1)) * std::cos(tau * u2);
                const double sample = static_cast<double>(mean) + static_cast<double>(stddev) * z;
                if (sample < -limit || sample > limit)
                    return detail::fail(ErrorCode::unsupported, "Normal sample exceeds finite f32 range");
                value = static_cast<float>(sample);
            }
            auto written = detail::linear(dest, i, value);
            if (!written) return std::unexpected(written.error());
        }
        rng = std::move(pending_rng);
        return std::move(*output);
    });
}

Result<DropoutResult> dropout(TensorView input, float p, RandomGenerator& rng, bool training) {
    return detail::guard([&]() -> Result<DropoutResult> {
        if (auto status = probability_status(p); !status) return std::unexpected(status.error());
        if (auto status = detail::f32_view(input); !status) return std::unexpected(status.error());
        auto count = elements(input.shape());
        if (!count) return std::unexpected(count.error());
        auto output = Tensor::allocate(DType::f32, input.shape());
        if (!output) return std::unexpected(output.error());
        auto mask = Tensor::allocate(DType::u8, input.shape());
        if (!mask) return std::unexpected(mask.error());
        auto dest = output->view();
        auto mask_dest = mask->view();
        const bool active = training && p != 0.0f;
        const double scale = 1.0 / (1.0 - static_cast<double>(p));
        for (std::size_t i = 0; i < *count; ++i) {
            auto value = detail::linear(input, i);
            if (!value) return std::unexpected(value.error());
            const bool keep = !active || static_cast<double>(rng.uniform01()) >= static_cast<double>(p);
            write_mask(mask_dest, i, static_cast<std::uint8_t>(keep));
            const float result = !keep ? 0.0f : active ? static_cast<float>(static_cast<double>(*value) * scale) : *value;
            auto written = detail::linear(dest, i, result);
            if (!written) return std::unexpected(written.error());
        }
        return DropoutResult{std::move(*output), std::move(*mask)};
    });
}

Result<Tensor> dropout_backward(TensorView gradient, TensorView mask, float p) {
    return detail::guard([&]() -> Result<Tensor> {
        if (auto status = probability_status(p); !status) return std::unexpected(status.error());
        if (auto status = detail::f32_view(gradient); !status) return std::unexpected(status.error());
        if (mask.dtype() != DType::u8)
            return detail::fail(ErrorCode::dtype, "Dropout mask must have u8 dtype");
        if (auto status = detail::view_status(mask); !status) return std::unexpected(status.error());
        if (gradient.shape() != mask.shape())
            return detail::fail(ErrorCode::unsupported, "Dropout gradient and mask shapes must match");
        auto count = elements(gradient.shape());
        if (!count) return std::unexpected(count.error());
        // Packing also handles masks with non-contiguous layouts.
        auto packed_mask = pack(mask);
        if (!packed_mask) return std::unexpected(packed_mask.error());
        auto mask_view = packed_mask->view();
        auto output = Tensor::allocate(DType::f32, gradient.shape());
        if (!output) return std::unexpected(output.error());
        auto dest = output->view();
        const double scale = 1.0 / (1.0 - static_cast<double>(p));
        for (std::size_t i = 0; i < *count; ++i) {
            std::uint8_t keep;
            std::memcpy(&keep, mask_view.storage.data() + i, sizeof(keep));
            if (keep > 1)
                return detail::fail(ErrorCode::unsupported, "Dropout mask values must be 0 or 1");
            auto value = detail::linear(gradient, i);
            if (!value) return std::unexpected(value.error());
            const float result = keep ? static_cast<float>(static_cast<double>(*value) * scale) : 0.0f;
            auto written = detail::linear(dest, i, result);
            if (!written) return std::unexpected(written.error());
        }
        return std::move(*output);
    });
}

} // namespace cx::tensor
