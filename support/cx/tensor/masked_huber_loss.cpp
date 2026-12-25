// SPDX-License-Identifier: Apache-2.0
#include "masked_huber_loss.hpp"
#include "cpu_detail.hpp"

#include <cmath>
#include <cstddef>
#include <expected>
#include <limits>
#include <string>
#include <utility>

namespace cx::tensor {
namespace {

// NOTE: Exact ErrorCode enumerator for invalid shape/domain/value is unverified
// because tensor.hpp was not provided in source references.
constexpr ErrorCode kInvalidValueError = ErrorCode::bounds;

Result<std::size_t> logical_element_count(const Shape& shape) {
    std::size_t count = 1;
    for (std::size_t dim : shape) {
        if (dim == 0) {
            return 0;
        }
        if (count > std::numeric_limits<std::size_t>::max() / dim) {
            return detail::fail(ErrorCode::bounds,
                                "Tensor logical element count overflows size_t");
        }
        count *= dim;
    }
    return count;
}

// NOTE: Tensor allocation and MutableTensorView conversion depend on tensor.hpp
// APIs (omitted from provided source references).
Result<Tensor> allocate_contiguous_f32_tensor(const Shape& shape) {
    return detail::guard([&]() -> Result<Tensor> {
        return Tensor::zeros(DType::f32, shape);
    });
}

MutableTensorView mutable_f32_view(Tensor& tensor) {
    return tensor.view();
}

Result<void> validate_common_inputs(TensorView prediction, TensorView target,
                                    float delta, MeanLossOptions options) {
    (void)options.nonfinite_policy;
    if (!std::isfinite(delta) || delta <= 0.0f) {
        return detail::fail(kInvalidValueError,
                            "Huber delta must be finite and strictly positive");
    }
    if (auto status = detail::f32_view(prediction); !status) {
        return std::unexpected(status.error());
    }
    if (auto status = detail::f32_view(target); !status) {
        return std::unexpected(status.error());
    }
    if (prediction.layout.shape != target.layout.shape) {
        return detail::fail(kInvalidValueError,
                            "Masked Huber loss requires equal prediction and target shapes");
    }
    return {};
}

template <class ReadMask>
Result<LossResult> compute_masked_huber_loss(TensorView prediction,
                                             TensorView target,
                                             std::size_t total_elements,
                                             float delta,
                                             MeanLossOptions options,
                                             ReadMask&& read_mask_included) {
    const double delta_d = static_cast<double>(delta);
    double loss_sum = 0.0;
    std::size_t included_count = 0;

    // Pass 1: Validate all elements (including excluded ones) and accumulate loss.
    for (std::size_t i = 0; i < total_elements; ++i) {
        auto pred = detail::linear(prediction, i);
        if (!pred) {
            return std::unexpected(pred.error());
        }
        auto tgt = detail::linear(target, i);
        if (!tgt) {
            return std::unexpected(tgt.error());
        }
        auto included = read_mask_included(i);
        if (!included) {
            return std::unexpected(included.error());
        }
        if (!std::isfinite(*pred) || !std::isfinite(*tgt)) {
            return detail::fail(kInvalidValueError,
                                "Masked Huber loss rejects nonfinite inputs");
        }

        if (*included) {
            ++included_count;
            const double diff = static_cast<double>(*pred) - static_cast<double>(*tgt);
            const double abs_diff = std::abs(diff);
            loss_sum += (abs_diff <= delta_d)
                            ? (0.5 * diff * diff)
                            : (delta_d * (abs_diff - 0.5 * delta_d));
        }
    }

    if (included_count == 0) {
        if (options.empty_policy == EmptyLossPolicy::error) {
            return detail::fail(kInvalidValueError,
                                "Masked Huber loss requires at least one included element");
        }
        auto gradient = allocate_contiguous_f32_tensor(prediction.layout.shape);
        if (!gradient) {
            return std::unexpected(gradient.error());
        }
        return LossResult{0.0f, std::move(*gradient)};
    }

    auto gradient = allocate_contiguous_f32_tensor(prediction.layout.shape);
    if (!gradient) {
        return std::unexpected(gradient.error());
    }
    MutableTensorView grad_view = mutable_f32_view(*gradient);
    const double count_d = static_cast<double>(included_count);

    // Pass 2: Compute analytic gradients normalized by included element count.
    for (std::size_t i = 0; i < total_elements; ++i) {
        auto included = read_mask_included(i);
        if (!included) {
            return std::unexpected(included.error());
        }

        float grad_value = 0.0f;
        if (*included) {
            auto pred = detail::linear(prediction, i);
            if (!pred) {
                return std::unexpected(pred.error());
            }
            auto tgt = detail::linear(target, i);
            if (!tgt) {
                return std::unexpected(tgt.error());
            }
            const double diff = static_cast<double>(*pred) - static_cast<double>(*tgt);
            const double abs_diff = std::abs(diff);
            const double unnorm_grad =
                (abs_diff <= delta_d) ? diff : std::copysign(delta_d, diff);
            grad_value = static_cast<float>(unnorm_grad / count_d);
        }

        if (auto status = detail::linear(grad_view, i, grad_value); !status) {
            return std::unexpected(status.error());
        }
    }

    const auto mean=loss_sum/count_d;
    if (!std::isfinite(mean) || mean>std::numeric_limits<float>::max())
        return detail::fail(ErrorCode::overflow,"Masked Huber loss is outside finite F32");
    return LossResult{static_cast<float>(mean), std::move(*gradient)};
}

} // namespace

Result<LossResult> masked_huber_loss(TensorView prediction, TensorView target,
                                    TensorView mask, float delta,
                                    MeanLossOptions options) {
    return detail::guard([&]() -> Result<LossResult> {
        if (auto status = validate_common_inputs(prediction, target, delta, options);
            !status) {
            return std::unexpected(status.error());
        }
        if (mask.dtype()!=DType::u8) {
            if (auto status=detail::f32_view(mask); !status) return std::unexpected(status.error());
        } else if (auto status=detail::view_status(mask); !status) return std::unexpected(status.error());
        if (mask.layout.shape != prediction.layout.shape) {
            return detail::fail(kInvalidValueError,
                                "Masked Huber loss requires mask shape to match prediction");
        }
        auto total = logical_element_count(prediction.layout.shape);
        if (!total) {
            return std::unexpected(total.error());
        }

        auto read_mask = [&](std::size_t index) -> Result<bool> {
            if (mask.dtype()==DType::u8) {
                auto logical=index_from_linear(mask.shape(),index);
                auto offset=locate(mask.layout,logical,mask.storage.size());
                if (!offset) return std::unexpected(offset.error());
                const auto byte=std::to_integer<unsigned>(mask.storage[*offset]);
                if (byte==0) return false;
                if (byte==1) return true;
            } else {
                auto value=detail::linear(mask,index);
                if (!value) return std::unexpected(value.error());
                if (*value==1.0f) return true;
                if (*value==0.0f) return false;
            }
            return detail::fail(kInvalidValueError,
                                "Masked Huber loss mask entries must be 0 or 1");
        };

        return compute_masked_huber_loss(prediction, target, *total, delta, options,
                                         read_mask);
    });
}

Result<LossResult> masked_huber_loss(TensorView prediction, TensorView target,
                                    std::span<const std::uint8_t> mask,
                                    float delta, MeanLossOptions options) {
    return detail::guard([&]() -> Result<LossResult> {
        if (auto status = validate_common_inputs(prediction, target, delta, options);
            !status) {
            return std::unexpected(status.error());
        }
        auto total = logical_element_count(prediction.layout.shape);
        if (!total) {
            return std::unexpected(total.error());
        }
        if (mask.size() != *total) {
            return detail::fail(kInvalidValueError,
                                "Masked Huber loss mask length must match logical element count");
        }

        auto read_mask = [&](std::size_t index) -> Result<bool> {
            const std::uint8_t value = mask[index];
            if (value == 1) {
                return true;
            }
            if (value == 0) {
                return false;
            }
            return detail::fail(kInvalidValueError,
                                "Masked Huber loss mask entries must be 0 or 1");
        };

        return compute_masked_huber_loss(prediction, target, *total, delta, options,
                                         read_mask);
    });
}

Result<LossResult> masked_huber_loss(TensorView prediction, TensorView target,
                                    std::span<const bool> mask, float delta,
                                    MeanLossOptions options) {
    return detail::guard([&]() -> Result<LossResult> {
        if (auto status = validate_common_inputs(prediction, target, delta, options);
            !status) {
            return std::unexpected(status.error());
        }
        auto total = logical_element_count(prediction.layout.shape);
        if (!total) {
            return std::unexpected(total.error());
        }
        if (mask.size() != *total) {
            return detail::fail(kInvalidValueError,
                                "Masked Huber loss mask length must match logical element count");
        }

        auto read_mask = [&](std::size_t index) -> Result<bool> {
            return mask[index];
        };

        return compute_masked_huber_loss(prediction, target, *total, delta, options,
                                         read_mask);
    });
}

} // namespace cx::tensor
