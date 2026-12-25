// SPDX-License-Identifier: Apache-2.0
#include "log_softmax.hpp"
#include "cpu_detail.hpp"
#include <cmath>
#include <limits>

namespace cx::tensor {

Result<Tensor> log_softmax(TensorView input, std::size_t axis) {
    return detail::guard([&]() -> Result<Tensor> {
        if (auto status = detail::f32_view(input); !status)
            return std::unexpected(status.error());

        const auto& shape = input.layout.shape;
        if (axis >= shape.size())
            return detail::fail(ErrorCode::invalid_axis,
                                "Log-softmax axis is outside rank");

        auto output = Tensor::allocate(DType::f32, shape);
        if (!output) return std::unexpected(output.error());

        const std::size_t width = shape[axis];
        if (width == 0) return std::move(*output);

        Shape outer = shape;
        outer.erase(outer.begin() + static_cast<std::ptrdiff_t>(axis));
        auto count = elements(outer);
        if (!count) return std::unexpected(count.error());

        auto destination = output->view();
        for (std::size_t slice = 0; slice < *count; ++slice) {
            const Shape base = index_from_linear(outer, slice);
            float maximum = -std::numeric_limits<float>::infinity();
            bool has_nan = false;
            std::size_t positive_infinities = 0;

            for (std::size_t k = 0; k < width; ++k) {
                auto value = read_f32(
                    input, detail::axis_index(shape, axis, base, k));
                if (!value) return std::unexpected(value.error());
                has_nan = has_nan || std::isnan(*value);
                if (*value == std::numeric_limits<float>::infinity())
                    ++positive_infinities;
                if (*value > maximum) maximum = *value;
            }

            const bool all_negative_infinity =
                maximum == -std::numeric_limits<float>::infinity();
            double exponential_other = 0.0;
            bool removed_maximum = false;
            if (!has_nan && positive_infinities == 0 &&
                !all_negative_infinity) {
                for (std::size_t k = 0; k < width; ++k) {
                    auto value = read_f32(
                        input, detail::axis_index(shape, axis, base, k));
                    if (!value) return std::unexpected(value.error());
                    // Remove one exact exp(0) term and use log1p so even a
                    // tiny non-max probability remains visible in log p_max.
                    if(!removed_maximum && *value==maximum) {
                        removed_maximum=true;
                        continue;
                    }
                    exponential_other += std::exp(static_cast<double>(*value)-maximum);
                }
            }

            for (std::size_t k = 0; k < width; ++k) {
                const Shape index = detail::axis_index(shape, axis, base, k);
                auto value = read_f32(input, index);
                if (!value) return std::unexpected(value.error());

                float result;
                if (has_nan) {
                    result = std::numeric_limits<float>::quiet_NaN();
                } else if (positive_infinities != 0) {
                    result = *value == std::numeric_limits<float>::infinity()
                        ? static_cast<float>(-std::log(
                              static_cast<double>(positive_infinities)))
                        : -std::numeric_limits<float>::infinity();
                } else if (all_negative_infinity) {
                    result = static_cast<float>(-std::log(
                        static_cast<double>(width)));
                } else {
                    result = static_cast<float>(
                        static_cast<double>(*value) - maximum -
                        std::log1p(exponential_other));
                }

                auto written = write_f32(destination, index, result);
                if (!written) return std::unexpected(written.error());
            }
        }
        return std::move(*output);
    });
}

Result<NegativeLogLikelihoodResult> negative_log_likelihood(
    TensorView log_probabilities,
    std::span<const std::size_t> labels,
    NegativeLogLikelihoodOptions options) {
    return detail::guard([&]() -> Result<NegativeLogLikelihoodResult> {
        if (auto status = detail::f32_view(log_probabilities); !status)
            return std::unexpected(status.error());

        const auto& shape = log_probabilities.layout.shape;
        if (shape.size() != 2)
            return detail::fail(ErrorCode::invalid_shape,
                                "Negative log likelihood input must have rank two");
        const std::size_t rows = shape[0];
        const std::size_t classes = shape[1];
        if (labels.size() != rows)
            return detail::fail(ErrorCode::invalid_shape,
                                "Label count must equal the number of rows");

        std::size_t included = 0;
        double total = 0.0;
        for (std::size_t row = 0; row < rows; ++row) {
            const std::size_t label = labels[row];
            if (options.ignored_id && label == *options.ignored_id) continue;
            if (label >= classes)
                return detail::fail(ErrorCode::index,
                                    "Label ID is outside the class dimension");
            auto value = read_f32(log_probabilities,
                                  Shape{row, label});
            if (!value) return std::unexpected(value.error());
            total -= static_cast<double>(*value);
            ++included;
        }

        if (included == 0 && options.empty_policy ==
                                 EmptyNegativeLogLikelihoodPolicy::error)
            return detail::fail(ErrorCode::invalid_data,
                                "Negative log likelihood has no included rows");

        auto gradient = Tensor::allocate(DType::f32, shape);
        if (!gradient) return std::unexpected(gradient.error());
        auto destination = gradient->view();
        const float target_gradient = included == 0
            ? 0.0f
            : -1.0f / static_cast<float>(included);
        for (std::size_t row = 0; row < rows; ++row) {
            for (std::size_t column = 0; column < classes; ++column) {
                const bool included_row =
                    !(options.ignored_id && labels[row] == *options.ignored_id);
                const float value = included_row && labels[row] == column
                    ? target_gradient
                    : 0.0f;
                auto written = write_f32(destination, Shape{row, column}, value);
                if (!written) return std::unexpected(written.error());
            }
        }

        return NegativeLogLikelihoodResult{
            included == 0 ? 0.0f : static_cast<float>(total / included),
            std::move(*gradient)};
    });
}

} // namespace cx::tensor
