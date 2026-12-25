// SPDX-License-Identifier: Apache-2.0
#include "cosine_similarity_backward.hpp"
#include "cpu_detail.hpp"
#include <cmath>
#include <limits>
#include <vector>

namespace cx::tensor {
namespace {

// Convert an already validated logical index to a row-major element number.
std::size_t linear_index(const Shape& shape, const Shape& index) {
    std::size_t result = 0;
    for (std::size_t d = 0; d < shape.size(); ++d)
        result = result * shape[d] + index[d];
    return result;
}

struct CompensatedSum {
    double sum = 0.0, correction = 0.0;
    void add(double term) {
        const double next = sum + term;
        if (std::isfinite(sum) && std::isfinite(term) && std::isfinite(next))
            correction += std::abs(sum) >= std::abs(term)
                ? (sum-next)+term : (term-next)+sum;
        else correction = 0;
        sum = next;
    }
    double value() const { return sum + correction; }
};

} // namespace

Result<std::pair<Tensor, Tensor>> cosine_similarity_backward(
    TensorView lhs, TensorView rhs, TensorView output_gradient,
    std::ptrdiff_t axis, bool keep_dims, double epsilon, std::size_t max_bytes) {
    return detail::guard([&]() -> Result<std::pair<Tensor, Tensor>> {
        if (auto status = detail::f32_view(lhs); !status)
            return std::unexpected(status.error());
        if (auto status = detail::f32_view(rhs); !status)
            return std::unexpected(status.error());
        if (auto status = detail::f32_view(output_gradient); !status)
            return std::unexpected(status.error());
        if (!std::isfinite(epsilon) || epsilon < 0.0)
            return detail::fail(ErrorCode::invalid_data, "Cosine epsilon must be finite and nonnegative");

        auto shape = broadcast_shape(lhs.shape(), rhs.shape());
        if (!shape) return std::unexpected(shape.error());
        const auto rank = static_cast<std::ptrdiff_t>(shape->size());
        if (axis < -rank || axis >= rank)
            return detail::fail(ErrorCode::invalid_axis, "Cosine axis is outside the broadcast rank");
        if (axis < 0) axis += rank;
        const auto dim = static_cast<std::size_t>(axis);
        const auto length = (*shape)[dim];
        Shape output_shape = *shape;
        if (keep_dims) output_shape[dim] = 1;
        else output_shape.erase(output_shape.begin() + axis);
        if (output_gradient.shape() != output_shape)
            return detail::fail(ErrorCode::incompatible_shape, "Output gradient shape does not match cosine output");

        auto count_lhs = elements(lhs.shape());
        if (!count_lhs) return std::unexpected(count_lhs.error());
        auto count_rhs = elements(rhs.shape());
        if (!count_rhs) return std::unexpected(count_rhs.error());
        auto groups = elements(output_shape);
        if (!groups) return std::unexpected(groups.error());
        auto grad_lhs = Tensor::allocate(DType::f32, lhs.shape(), max_bytes);
        if (!grad_lhs) return std::unexpected(grad_lhs.error());
        auto grad_rhs = Tensor::allocate(DType::f32, rhs.shape(), max_bytes);
        if (!grad_rhs) return std::unexpected(grad_rhs.error());

        // Accumulate in double before converting each original input element.
        if (*count_lhs > default_max_bytes / sizeof(CompensatedSum) ||
            *count_rhs > default_max_bytes / sizeof(CompensatedSum) - *count_lhs)
            return detail::fail(ErrorCode::allocation, "Cosine gradient workspace exceeds byte budget");
        std::vector<CompensatedSum> left_sum(*count_lhs);
        std::vector<CompensatedSum> right_sum(*count_rhs);
        Shape index(shape->size(), 0);
        for (std::size_t group = 0; group < *groups; ++group) {
            const auto outer = index_from_linear(output_shape, group);
            for (std::size_t d = 0, j = 0; d < index.size(); ++d) {
                if (d != dim) index[d] = outer[j++];
                else if (keep_dims) ++j;
            }
            auto upstream = read_f32(output_gradient, outer);
            if (!upstream) return std::unexpected(upstream.error());
            double dot = 0.0, left_sq = 0.0, right_sq = 0.0;
            bool has_nan = false;
            for (std::size_t k = 0; k < length; ++k) {
                index[dim] = k;
                auto a = read_f32(lhs, broadcast_index(index, lhs.shape()));
                if (!a) return std::unexpected(a.error());
                auto b = read_f32(rhs, broadcast_index(index, rhs.shape()));
                if (!b) return std::unexpected(b.error());
                const double x = *a, y = *b;
                has_nan = has_nan || std::isnan(x) || std::isnan(y);
                dot += x * y;
                left_sq += x * x;
                right_sq += y * y;
            }
            const double left_norm = std::sqrt(left_sq);
            const double right_norm = std::sqrt(right_sq);
            if (!has_nan && (left_norm <= epsilon || right_norm <= epsilon)) continue;
            const double cosine = has_nan ? std::numeric_limits<double>::quiet_NaN()
                                          : dot / (left_norm * right_norm);
            for (std::size_t k = 0; k < length; ++k) {
                index[dim] = k;
                const auto li = broadcast_index(index, lhs.shape());
                const auto ri = broadcast_index(index, rhs.shape());
                auto a = read_f32(lhs, li);
                if (!a) return std::unexpected(a.error());
                auto b = read_f32(rhs, ri);
                if (!b) return std::unexpected(b.error());
                const double x = *a, y = *b;
                const double dx = y / (left_norm * right_norm) - cosine * x / left_sq;
                const double dy = x / (left_norm * right_norm) - cosine * y / right_sq;
                left_sum[linear_index(lhs.shape(), li)].add(static_cast<double>(*upstream) * dx);
                right_sum[linear_index(rhs.shape(), ri)].add(static_cast<double>(*upstream) * dy);
            }
        }
        auto left_view = grad_lhs->view();
        auto right_view = grad_rhs->view();
        for (std::size_t i = 0; i < *count_lhs; ++i) {
            auto status = write_f32(left_view, index_from_linear(lhs.shape(), i), static_cast<float>(left_sum[i].value()));
            if (!status) return std::unexpected(status.error());
        }
        for (std::size_t i = 0; i < *count_rhs; ++i) {
            auto status = write_f32(right_view, index_from_linear(rhs.shape(), i), static_cast<float>(right_sum[i].value()));
            if (!status) return std::unexpected(status.error());
        }
        return std::pair<Tensor, Tensor>{std::move(*grad_lhs), std::move(*grad_rhs)};
    });
}

} // namespace cx::tensor
