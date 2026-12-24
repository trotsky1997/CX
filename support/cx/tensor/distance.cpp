// SPDX-License-Identifier: Apache-2.0
#include "distance.hpp"
#include "cpu_detail.hpp"
#include <cmath>
#include <limits>
#include <utility>

namespace cx::tensor {
namespace {

enum class DistanceOp { dot, l1, l2, cosine };

Result<Tensor> evaluate(DistanceOp op, TensorView lhs, TensorView rhs,
                        std::ptrdiff_t axis, bool keep_dims, double epsilon) {
    return detail::guard([&]() -> Result<Tensor> {
        if (auto status = detail::f32_view(lhs); !status)
            return std::unexpected(status.error());
        if (auto status = detail::f32_view(rhs); !status)
            return std::unexpected(status.error());
        if (op == DistanceOp::cosine && (!std::isfinite(epsilon) || epsilon < 0.0))
            return detail::fail(ErrorCode::invalid_data, "Cosine epsilon must be finite and nonnegative");

        auto shape = broadcast_shape(lhs.shape(), rhs.shape());
        if (!shape) return std::unexpected(shape.error());
        const auto rank = static_cast<std::ptrdiff_t>(shape->size());
        if (axis < -rank || axis >= rank)
            return detail::fail(ErrorCode::invalid_axis, "Distance axis is outside the broadcast rank");
        if (axis < 0) axis += rank;
        const auto dim = static_cast<std::size_t>(axis);
        const auto length = (*shape)[dim];
        Shape out_shape = *shape;
        if (keep_dims) out_shape[dim] = 1;
        else out_shape.erase(out_shape.begin() + axis);

        auto count = elements(out_shape);
        if (!count) return std::unexpected(count.error());
        auto output = Tensor::allocate(DType::f32, out_shape);
        if (!output) return std::unexpected(output.error());
        auto destination = output->view();
        Shape index(shape->size(), 0);
        for (std::size_t group = 0; group < *count; ++group) {
            auto outer = index_from_linear(out_shape, group);
            for (std::size_t d = 0, j = 0; d < index.size(); ++d) {
                if (d != dim) index[d] = outer[j++];
                else if (keep_dims) ++j;
            }
            double sum = 0.0;
            double left_sq = 0.0;
            double right_sq = 0.0;
            bool has_nan = false;
            for (std::size_t k = 0; k < length; ++k) {
                index[dim] = k;
                auto a = read_f32(lhs, broadcast_index(index, lhs.shape()));
                if (!a) return std::unexpected(a.error());
                auto b = read_f32(rhs, broadcast_index(index, rhs.shape()));
                if (!b) return std::unexpected(b.error());
                const double x = *a;
                const double y = *b;
                switch (op) {
                case DistanceOp::dot:
                    sum += x * y;
                    break;
                case DistanceOp::l1:
                    sum += std::abs(x - y);
                    break;
                case DistanceOp::l2: {
                    const double diff = x - y;
                    sum += diff * diff;
                    break;
                }
                case DistanceOp::cosine:
                    has_nan = has_nan || std::isnan(x) || std::isnan(y);
                    sum += x * y;
                    left_sq += x * x;
                    right_sq += y * y;
                    break;
                }
            }
            double value = sum;
            if (op == DistanceOp::l2) value = std::sqrt(sum);
            if (op == DistanceOp::cosine) {
                const double left_norm = std::sqrt(left_sq);
                const double right_norm = std::sqrt(right_sq);
                if (has_nan) value = std::numeric_limits<double>::quiet_NaN();
                else if (left_norm <= epsilon || right_norm <= epsilon) value = 0.0;
                else value = sum / (left_norm * right_norm);
            }
            auto written = write_f32(destination, outer, static_cast<float>(value));
            if (!written) return std::unexpected(written.error());
        }
        return std::move(*output);
    });
}

} // namespace

Result<Tensor> dot(TensorView lhs, TensorView rhs, std::ptrdiff_t axis, bool keep_dims) {
    return evaluate(DistanceOp::dot, std::move(lhs), std::move(rhs), axis, keep_dims, 0.0);
}

Result<Tensor> l1_distance(TensorView lhs, TensorView rhs, std::ptrdiff_t axis, bool keep_dims) {
    return evaluate(DistanceOp::l1, std::move(lhs), std::move(rhs), axis, keep_dims, 0.0);
}

Result<Tensor> l2_distance(TensorView lhs, TensorView rhs, std::ptrdiff_t axis, bool keep_dims) {
    return evaluate(DistanceOp::l2, std::move(lhs), std::move(rhs), axis, keep_dims, 0.0);
}

Result<Tensor> cosine_similarity(TensorView lhs, TensorView rhs, std::ptrdiff_t axis,
                                 bool keep_dims, double epsilon) {
    return evaluate(DistanceOp::cosine, std::move(lhs), std::move(rhs), axis, keep_dims, epsilon);
}

} // namespace cx::tensor
