// SPDX-License-Identifier: Apache-2.0
#include "dropout.hpp"
#include "cpu_detail.hpp"
#include <cmath>
#include <cstring>

namespace cx::tensor {
namespace {

Result<void> check_rate(float rate) {
    if (!std::isfinite(rate) || rate < 0.0f || rate >= 1.0f)
        return detail::fail(ErrorCode::unsupported,
                            "Dropout rate must be finite and in [0, 1)");
    return {};
}

Result<void> check_stop(std::stop_token stop) {
    if (stop.stop_requested())
        return detail::fail(ErrorCode::cancelled, "Dropout cancelled");
    return {};
}

// A U8 tensor has one byte per element. Resolve the layout by packing it
// before indexing its storage, including for strided and broadcast views.
void store_mask(MutableTensorView mask, std::size_t i, std::uint8_t value) {
    std::memcpy(mask.storage.data() + i, &value, sizeof(value));
}

} // namespace

Result<DropoutResult> dropout(TensorView input, float rate, std::uint32_t seed,
                              bool training, DropoutOptions options) {
    return detail::guard([&]() -> Result<DropoutResult> {
        if (auto s = check_rate(rate); !s) return std::unexpected(s.error());
        if (auto s = check_stop(options.stop); !s) return std::unexpected(s.error());
        if (auto s = detail::f32_view(input); !s) return std::unexpected(s.error());
        auto count = elements(input.shape());
        if (!count) return std::unexpected(count.error());
        auto output = Tensor::allocate(DType::f32, input.shape(), options.max_bytes);
        if (!output) return std::unexpected(output.error());
        auto mask = Tensor::allocate(DType::u8, input.shape(), options.max_bytes);
        if (!mask) return std::unexpected(mask.error());
        auto dest = output->view();
        auto mask_dest = mask->view();
        RandomGenerator rng(seed);
        const bool active = training && rate != 0.0f;
        const double scale = 1.0 / (1.0 - static_cast<double>(rate));
        for (std::size_t i = 0; i < *count; ++i) {
            if ((i & 1023u) == 0) {
                if (auto s = check_stop(options.stop); !s) return std::unexpected(s.error());
            }
            auto value = detail::linear(input, i);
            if (!value) return std::unexpected(value.error());
            const bool keep = !active || rng.uniform01() >= rate;
            store_mask(mask_dest, i, static_cast<std::uint8_t>(keep));
            const float result = !keep ? 0.0f : active
                ? static_cast<float>(static_cast<double>(*value) * scale) : *value;
            auto written = detail::linear(dest, i, result);
            if (!written) return std::unexpected(written.error());
        }
        return DropoutResult{std::move(*output), std::move(*mask)};
    });
}

Result<Tensor> dropout_backward(TensorView gradient, TensorView mask, float rate,
                                DropoutOptions options) {
    return detail::guard([&]() -> Result<Tensor> {
        if (auto s = check_rate(rate); !s) return std::unexpected(s.error());
        if (auto s = check_stop(options.stop); !s) return std::unexpected(s.error());
        if (auto s = detail::f32_view(gradient); !s) return std::unexpected(s.error());
        if (mask.dtype() != DType::u8)
            return detail::fail(ErrorCode::dtype, "Dropout mask must have u8 dtype");
        if (auto s = detail::view_status(mask); !s) return std::unexpected(s.error());
        if (gradient.shape() != mask.shape())
            return detail::fail(ErrorCode::unsupported, "Dropout gradient and mask shapes must match");
        auto count = elements(gradient.shape());
        if (!count) return std::unexpected(count.error());
        auto output = Tensor::allocate(DType::f32, gradient.shape(), options.max_bytes);
        if (!output) return std::unexpected(output.error());
        auto packed = pack(mask, options.max_bytes);
        if (!packed) return std::unexpected(packed.error());
        const auto mask_view = packed->view();
        auto dest = output->view();
        const double scale = 1.0 / (1.0 - static_cast<double>(rate));
        for (std::size_t i = 0; i < *count; ++i) {
            if ((i & 1023u) == 0) {
                if (auto s = check_stop(options.stop); !s) return std::unexpected(s.error());
            }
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
