// SPDX-License-Identifier: Apache-2.0
#include "masked_mse_loss.hpp"
#include "cpu_detail.hpp"

#include <cmath>
#include <cstddef>
#include <limits>
#include <utility>

namespace cx::tensor {
namespace {

Result<std::size_t> logical_element_count(const Shape& shape) {
    std::size_t count = 1;
    for (std::size_t dim : shape) {
        if (dim == 0) {
            return 0;
        }
        if (count > std::numeric_limits<std::size_t>::max() / dim) {
            return detail::fail(ErrorCode::bounds, "Tensor logical element count overflows size_t");
        }
        count *= dim;
    }
    return count;
}

Result<std::size_t> validate_inputs(TensorView prediction, TensorView target) {
    if (auto status = detail::f32_view(prediction); !status) {
        return std::unexpected(status.error());
    }
    if (auto status = detail::f32_view(target); !status) {
        return std::unexpected(status.error());
    }
    if (prediction.layout.shape != target.layout.shape) {
        return detail::fail(ErrorCode::bounds, "Masked MSE requires equal prediction and target shapes");
    }
    return logical_element_count(prediction.layout.shape);
}

template<class ReadMask>
Result<LossResult> compute_masked_mse(TensorView prediction, TensorView target,
                                      std::size_t total, MeanLossOptions options,
                                      ReadMask&& read_mask) {
    double squared_sum = 0.0;
    std::size_t included_count = 0;
    for (std::size_t i = 0; i < total; ++i) {
        auto pred = detail::linear(prediction, i);
        if (!pred) return std::unexpected(pred.error());
        auto tgt = detail::linear(target, i);
        if (!tgt) return std::unexpected(tgt.error());
        auto included = read_mask(i);
        if (!included) return std::unexpected(included.error());
        if (!std::isfinite(*pred) || !std::isfinite(*tgt)) {
            return detail::fail(ErrorCode::bounds, "Masked MSE rejects nonfinite inputs");
        }
        if (*included) {
            ++included_count;
            const double diff = static_cast<double>(*pred) - static_cast<double>(*tgt);
            squared_sum += diff * diff;
        }
    }

    if (included_count == 0 && options.empty_policy == EmptyLossPolicy::error) {
        return detail::fail(ErrorCode::bounds, "Masked MSE requires at least one included element");
    }
    auto gradient = Tensor::zeros(DType::f32, prediction.layout.shape);
    if (!gradient) return std::unexpected(gradient.error());
    if (included_count == 0) {
        return LossResult{0.0f, std::move(*gradient)};
    }

    auto grad_view = gradient->view();
    const double count = static_cast<double>(included_count);
    for (std::size_t i = 0; i < total; ++i) {
        auto included = read_mask(i);
        if (!included) return std::unexpected(included.error());
        float value = 0.0f;
        if (*included) {
            auto pred = detail::linear(prediction, i);
            if (!pred) return std::unexpected(pred.error());
            auto tgt = detail::linear(target, i);
            if (!tgt) return std::unexpected(tgt.error());
            const double diff = static_cast<double>(*pred) - static_cast<double>(*tgt);
            const double derivative=2.0 * diff / count;
            if (!std::isfinite(derivative) || std::abs(derivative)>std::numeric_limits<float>::max())
                return detail::fail(ErrorCode::overflow,"Masked MSE gradient is outside finite F32");
            value = static_cast<float>(derivative);
        }
        if (auto status = detail::linear(grad_view, i, value); !status) {
            return std::unexpected(status.error());
        }
    }
    const double mean=squared_sum/count;
    if (!std::isfinite(mean) || mean>std::numeric_limits<float>::max())
        return detail::fail(ErrorCode::overflow,"Masked MSE loss is outside finite F32");
    return LossResult{static_cast<float>(mean), std::move(*gradient)};
}

template<class Mask>
Result<LossResult> compute_span_mask(TensorView prediction, TensorView target,
                                     std::span<const Mask> mask, MeanLossOptions options) {
    return detail::guard([&]() -> Result<LossResult> {
        auto total = validate_inputs(prediction, target);
        if (!total) return std::unexpected(total.error());
        if (mask.size() != *total) {
            return detail::fail(ErrorCode::bounds, "Masked MSE mask length must match logical element count");
        }
        auto read_mask = [&](std::size_t i) -> Result<bool> {
            if (mask[i] != 0 && mask[i] != 1) {
                return detail::fail(ErrorCode::bounds, "Masked MSE mask values must be 0 or 1");
            }
            return mask[i] != 0;
        };
        return compute_masked_mse(prediction, target, *total, options, read_mask);
    });
}

} // namespace

Result<LossResult> masked_mean_squared_error(TensorView prediction, TensorView target,
                                            TensorView mask, MeanLossOptions options) {
    return detail::guard([&]() -> Result<LossResult> {
        auto total = validate_inputs(prediction, target);
        if (!total) return std::unexpected(total.error());
        if (mask.dtype()!=DType::u8) {
            if (auto status = detail::f32_view(mask); !status) return std::unexpected(status.error());
        } else if (auto status = detail::view_status(mask); !status) return std::unexpected(status.error());
        if (mask.layout.shape != prediction.layout.shape) {
            return detail::fail(ErrorCode::bounds, "Masked MSE mask shape must match prediction");
        }
        auto read_mask = [&](std::size_t i) -> Result<bool> {
            if (mask.dtype()==DType::u8) {
                auto index=index_from_linear(mask.shape(),i);
                auto offset=locate(mask.layout,index,mask.storage.size());
                if (!offset) return std::unexpected(offset.error());
                const auto byte=std::to_integer<unsigned>(mask.storage[*offset]);
                if (byte==0) return false;
                if (byte==1) return true;
            } else {
                auto value=detail::linear(mask,i);
                if (!value) return std::unexpected(value.error());
                if (*value==0.0f) return false;
                if (*value==1.0f) return true;
            }
            return detail::fail(ErrorCode::bounds, "Masked MSE mask values must be 0 or 1");
        };
        return compute_masked_mse(prediction, target, *total, options, read_mask);
    });
}

Result<LossResult> masked_mean_squared_error(TensorView prediction, TensorView target,
                                            std::span<const std::uint8_t> mask,
                                            MeanLossOptions options) {
    return compute_span_mask(prediction, target, mask, options);
}

Result<LossResult> masked_mean_squared_error(TensorView prediction, TensorView target,
                                            std::span<const bool> mask, MeanLossOptions options) {
    return compute_span_mask(prediction, target, mask, options);
}

} // namespace cx::tensor
