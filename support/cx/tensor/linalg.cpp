// SPDX-License-Identifier: Apache-2.0
#include "linalg.hpp"
#include "cpu_detail.hpp"

#include <cmath>
#include <limits>

namespace cx::tensor {
namespace {
Result<void> finite_f32(TensorView value) {
    if (auto status = detail::f32_view(value); !status) return status;
    auto count = elements(value.shape());
    if (!count) return std::unexpected(count.error());
    for (std::size_t i = 0; i < *count; ++i) {
        auto x = detail::linear(value, i);
        if (!x) return std::unexpected(x.error());
        if (!std::isfinite(*x)) return detail::fail(ErrorCode::invalid_data, "Linear algebra input contains a nonfinite value");
    }
    return {};
}
}

Result<Tensor> cholesky(TensorView input, Triangle triangle, std::size_t max_bytes) {
    return detail::guard([&]() -> Result<Tensor> {
        if (auto status = finite_f32(input); !status) return std::unexpected(status.error());
        if (input.shape().size() != 2 || input.shape()[0] != input.shape()[1])
            return detail::fail(ErrorCode::invalid_shape, "Cholesky requires a square rank-2 matrix");
        const std::size_t n = input.shape()[0];
        auto output = Tensor::zeros(DType::f32, input.shape(), max_bytes);
        if (!output) return std::unexpected(output.error());
        auto out = output->view();
        for (std::size_t i = 0; i < n; ++i) {
            for (std::size_t j = 0; j <= i; ++j) {
                auto vi = read_f32(input, Shape{i, j});
                auto vj = read_f32(input, Shape{j, i});
                if (!vi || !vj) return std::unexpected((!vi ? vi.error() : vj.error()));
                if (std::abs(static_cast<double>(*vi) - *vj) > 1e-5 * (1.0 + std::max(std::abs(*vi), std::abs(*vj))))
                    return detail::fail(ErrorCode::invalid_data, "Cholesky input is not symmetric");
                double sum = *vi;
                for (std::size_t k = 0; k < j; ++k) {
                    auto x = read_f32(output->view(), Shape{i, k});
                    auto y = read_f32(output->view(), Shape{j, k});
                    if (!x || !y) return std::unexpected((!x ? x.error() : y.error()));
                    sum -= static_cast<double>(*x) * *y;
                }
                if (i == j) {
                    if (!(sum > 0.0) || !std::isfinite(sum)) return detail::fail(ErrorCode::invalid_data, "Cholesky matrix is not positive definite");
                    auto r = write_f32(out, Shape{i, j}, static_cast<float>(std::sqrt(sum)));
                    if (!r) return std::unexpected(r.error());
                } else {
                    auto d = read_f32(output->view(), Shape{j, j});
                    auto r = write_f32(out, Shape{i, j}, static_cast<float>(sum / *d));
                    if (!d || !r) return std::unexpected(!d ? d.error() : r.error());
                }
            }
        }
        if (triangle == Triangle::upper) {
            auto upper = Tensor::zeros(DType::f32, input.shape(), max_bytes);
            if (!upper) return std::unexpected(upper.error());
            auto dst = upper->view();
            for (std::size_t i = 0; i < n; ++i) for (std::size_t j = i; j < n; ++j) {
                auto x = read_f32(output->view(), Shape{j, i});
                auto r = write_f32(dst, Shape{i, j}, *x);
                if (!x || !r) return std::unexpected(!x ? x.error() : r.error());
            }
            return std::move(*upper);
        }
        return std::move(*output);
    });
}

Result<Tensor> triangular_solve(TensorView a, TensorView rhs, Triangle triangle, bool transpose, std::size_t max_bytes) {
    return detail::guard([&]() -> Result<Tensor> {
        if (auto s = finite_f32(a); !s) return std::unexpected(s.error());
        if (auto s = finite_f32(rhs); !s) return std::unexpected(s.error());
        if (a.shape().size() != 2 || a.shape()[0] != a.shape()[1] || (rhs.shape().size() != 1 && rhs.shape().size() != 2))
            return detail::fail(ErrorCode::invalid_shape, "Triangular solve requires square A and vector or matrix RHS");
        const auto n = a.shape()[0];
        if (rhs.shape()[0] != n) return detail::fail(ErrorCode::incompatible_shape, "RHS leading dimension must match A");
        const bool vector = rhs.shape().size() == 1;
        const auto cols = vector ? 1 : rhs.shape()[1];
        Shape shape = rhs.shape();
        auto output = Tensor::allocate(DType::f32, shape, max_bytes);
        if (!output) return std::unexpected(output.error());
        auto dst = output->view();
        const bool lower = (triangle == Triangle::lower) != transpose;
        for (std::size_t c = 0; c < cols; ++c) {
            for (std::size_t step = 0; step < n; ++step) {
                const std::size_t i = lower ? step : n - 1 - step;
                double sum = vector ? *read_f32(rhs, Shape{i}) : *read_f32(rhs, Shape{i, c});
                for (std::size_t j = 0; j < n; ++j) {
                    if ((lower && j < i) || (!lower && j > i)) {
                        auto av = transpose ? read_f32(a, Shape{j, i}) : read_f32(a, Shape{i, j});
                        auto xv = vector ? read_f32(output->view(), Shape{j}) : read_f32(output->view(), Shape{j, c});
                        if (!av || !xv) return std::unexpected(!av ? av.error() : xv.error());
                        sum -= static_cast<double>(*av) * *xv;
                    }
                }
                auto diagonal = read_f32(a, Shape{i, i});
                if (!diagonal || *diagonal == 0.0f) return detail::fail(ErrorCode::invalid_data, "Triangular solve has zero diagonal");
                float x = static_cast<float>(sum / *diagonal);
                if (!std::isfinite(x)) return detail::fail(ErrorCode::invalid_data, "Triangular solve produced a nonfinite value");
                auto r = vector ? write_f32(dst, Shape{i}, x) : write_f32(dst, Shape{i, c}, x);
                if (!r) return std::unexpected(r.error());
            }
        }
        return std::move(*output);
    });
}
} // namespace cx::tensor
