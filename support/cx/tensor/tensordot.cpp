// SPDX-License-Identifier: Apache-2.0
#include "tensordot.hpp"
#include "cpu_detail.hpp"
#include <cmath>

namespace cx::tensor {

Result<Tensor> tensordot(TensorView a, TensorView b,
                         std::span<const std::size_t> axes_a,
                         std::span<const std::size_t> axes_b,
                         std::size_t max_bytes) {
    return detail::guard([&]() -> Result<Tensor> {
        auto status_a = detail::f32_view(a);
        if (!status_a) return std::unexpected(status_a.error());
        auto status_b = detail::f32_view(b);
        if (!status_b) return std::unexpected(status_b.error());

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

        auto output = Tensor::allocate(DType::f32, output_shape, max_bytes);
        if (!output) return std::unexpected(output.error());
        auto output_count = elements(output_shape);
        if (!output_count) return std::unexpected(output_count.error());
        if (*output_count == 0) return std::move(*output);
        auto reduction_count = elements(reduction_shape);
        if (!reduction_count) return std::unexpected(reduction_count.error());

        Shape index_a(rank_a, 0);
        Shape index_b(rank_b, 0);
        auto out = output->view();
        for (std::size_t i = 0; i < *output_count; ++i) {
            const auto index_out = index_from_linear(output_shape, i);
            std::size_t j = 0;
            for (std::size_t d = 0; d < rank_a; ++d)
                if (!contracted_a[d]) index_a[d] = index_out[j++];
            for (std::size_t d = 0; d < rank_b; ++d)
                if (!contracted_b[d]) index_b[d] = index_out[j++];

            double sum = 0.0, correction = 0.0;
            for (std::size_t k = 0; k < *reduction_count; ++k) {
                const auto index_k = index_from_linear(reduction_shape, k);
                for (std::size_t d = 0; d < axes_a.size(); ++d) {
                    index_a[axes_a[d]] = index_k[d];
                    index_b[axes_b[d]] = index_k[d];
                }
                auto x = read_f32(a, index_a);
                if (!x) return std::unexpected(x.error());
                auto y = read_f32(b, index_b);
                if (!y) return std::unexpected(y.error());
                const double term = static_cast<double>(*x) * static_cast<double>(*y);
                const double next = sum + term;
                if (std::isfinite(sum) && std::isfinite(term))
                    correction += std::abs(sum) >= std::abs(term) ? (sum-next)+term : (term-next)+sum;
                else correction = 0.0;
                sum = next;
            }
            auto written = write_f32(out, index_out, static_cast<float>(sum+correction));
            if (!written) return std::unexpected(written.error());
        }
        return std::move(*output);
    });
}

} // namespace cx::tensor
