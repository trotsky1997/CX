// SPDX-License-Identifier: Apache-2.0
#include "tensordot_backward.hpp"
#include "cpu_detail.hpp"

namespace cx::tensor {

Result<std::pair<Tensor, Tensor>> tensordot_backward(
    TensorView a, TensorView b, TensorView output_gradient,
    std::span<const std::size_t> axes_a,
    std::span<const std::size_t> axes_b,
    std::size_t max_bytes) {
    return detail::guard([&]() -> Result<std::pair<Tensor, Tensor>> {
        auto status_a = detail::f32_view(a);
        if (!status_a) return std::unexpected(status_a.error());
        auto status_b = detail::f32_view(b);
        if (!status_b) return std::unexpected(status_b.error());
        auto status_gradient = detail::f32_view(output_gradient);
        if (!status_gradient) return std::unexpected(status_gradient.error());

        const auto rank_a = a.shape().size();
        const auto rank_b = b.shape().size();
        if (rank_a > max_rank || rank_b > max_rank)
            return detail::fail(ErrorCode::invalid_shape, "Input rank exceeds maximum");
        if (axes_a.size() != axes_b.size())
            return detail::fail(ErrorCode::invalid_axis, "Axis lists must have equal length");

        std::vector<bool> contracted_a(rank_a, false);
        std::vector<bool> contracted_b(rank_b, false);
        Shape reduction_shape;
        for (std::size_t i = 0; i < axes_a.size(); ++i) {
            const auto x = axes_a[i];
            const auto y = axes_b[i];
            if (x >= rank_a || y >= rank_b)
                return detail::fail(ErrorCode::invalid_axis, "Contraction axis out of range");
            if (contracted_a[x] || contracted_b[y])
                return detail::fail(ErrorCode::invalid_axis, "Repeated contraction axis");
            if (a.shape()[x] != b.shape()[y])
                return detail::fail(ErrorCode::incompatible_shape, "Contracted extents differ");
            contracted_a[x] = true;
            contracted_b[y] = true;
            reduction_shape.push_back(a.shape()[x]);
        }

        Shape output_shape;
        for (std::size_t i = 0; i < rank_a; ++i)
            if (!contracted_a[i]) output_shape.push_back(a.shape()[i]);
        for (std::size_t i = 0; i < rank_b; ++i)
            if (!contracted_b[i]) output_shape.push_back(b.shape()[i]);
        if (output_shape.size() > max_rank)
            return detail::fail(ErrorCode::invalid_shape, "Output rank exceeds maximum");
        if (output_gradient.shape() != output_shape)
            return detail::fail(ErrorCode::incompatible_shape,
                                "Output gradient shape does not match contraction output");

        auto gradient_a_result = Tensor::allocate(DType::f32, a.shape(), max_bytes);
        if (!gradient_a_result) return std::unexpected(gradient_a_result.error());
        auto gradient_b_result = Tensor::allocate(DType::f32, b.shape(), max_bytes);
        if (!gradient_b_result) return std::unexpected(gradient_b_result.error());
        Tensor gradient_a = std::move(*gradient_a_result);
        Tensor gradient_b = std::move(*gradient_b_result);

        auto count_a = elements(a.shape());
        if (!count_a) return std::unexpected(count_a.error());
        auto count_b = elements(b.shape());
        if (!count_b) return std::unexpected(count_b.error());
        auto count_out = elements(output_shape);
        if (!count_out) return std::unexpected(count_out.error());
        auto count_reduction = elements(reduction_shape);
        if (!count_reduction) return std::unexpected(count_reduction.error());

        auto grad_a_view = gradient_a.view();
        auto grad_b_view = gradient_b.view();
        for (std::size_t i = 0; i < *count_a; ++i) {
            const auto index = index_from_linear(a.shape(), i);
            auto written = write_f32(grad_a_view, index, 0.0f);
            if (!written) return std::unexpected(written.error());
        }
        for (std::size_t i = 0; i < *count_b; ++i) {
            const auto index = index_from_linear(b.shape(), i);
            auto written = write_f32(grad_b_view, index, 0.0f);
            if (!written) return std::unexpected(written.error());
        }

        Shape index_a(rank_a, 0);
        Shape index_b(rank_b, 0);
        for (std::size_t i = 0; i < *count_out; ++i) {
            const auto index_out = index_from_linear(output_shape, i);
            std::size_t output_axis = 0;
            for (std::size_t d = 0; d < rank_a; ++d)
                if (!contracted_a[d]) index_a[d] = index_out[output_axis++];
            for (std::size_t d = 0; d < rank_b; ++d)
                if (!contracted_b[d]) index_b[d] = index_out[output_axis++];

            auto upstream = read_f32(output_gradient, index_out);
            if (!upstream) return std::unexpected(upstream.error());
            for (std::size_t k = 0; k < *count_reduction; ++k) {
                const auto index_k = index_from_linear(reduction_shape, k);
                for (std::size_t d = 0; d < axes_a.size(); ++d) {
                    index_a[axes_a[d]] = index_k[d];
                    index_b[axes_b[d]] = index_k[d];
                }
                auto value_a = read_f32(a, index_a);
                if (!value_a) return std::unexpected(value_a.error());
                auto value_b = read_f32(b, index_b);
                if (!value_b) return std::unexpected(value_b.error());

                auto old_a = read_f32(gradient_a.view(), index_a);
                if (!old_a) return std::unexpected(old_a.error());
                auto write_a = write_f32(grad_a_view, index_a,
                                         *old_a + *upstream * *value_b);
                if (!write_a) return std::unexpected(write_a.error());
                auto old_b = read_f32(gradient_b.view(), index_b);
                if (!old_b) return std::unexpected(old_b.error());
                auto write_b = write_f32(grad_b_view, index_b,
                                         *old_b + *upstream * *value_a);
                if (!write_b) return std::unexpected(write_b.error());
            }
        }
        return std::pair<Tensor, Tensor>{std::move(gradient_a), std::move(gradient_b)};
    });
}

} // namespace cx::tensor
