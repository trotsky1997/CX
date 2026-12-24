// SPDX-License-Identifier: Apache-2.0
#include "scatter_reduce_backward.hpp"
#include "cpu_detail.hpp"
#include <vector>

namespace cx::tensor {
namespace {
using detail::fail;

Result<void> validate_backward(TensorView base, TensorView updates,
                               TensorView grad, const Indices& indices,
                               ScatterBackwardOp op) {
    if (op != ScatterBackwardOp::sum && op != ScatterBackwardOp::mean)
        return fail(ErrorCode::invalid_shape, "Scatter backward supports sum and mean only");
    auto b = detail::f32_view(base); if (!b) return b;
    auto u = detail::f32_view(updates); if (!u) return u;
    auto g = detail::f32_view(grad); if (!g) return g;
    if (grad.shape() != base.shape())
        return fail(ErrorCode::invalid_shape, "Output gradient shape must match base");
    auto count = elements(indices.shape);
    if (!count) return std::unexpected(count.error());
    if (*count != indices.values.size())
        return fail(ErrorCode::invalid_shape, "Indices shape does not match values");
    return {};
}

Result<ScatterGradients> backward_run(TensorView base, TensorView updates,
                                     TensorView grad, ScatterBackwardOp op,
                                     bool include_base, bool need_base,
                                     bool need_updates, std::size_t max_bytes,
                                     const std::vector<std::size_t>& destinations) {
    auto n = elements(base.shape());
    if (!n) return std::unexpected(n.error());
    auto un = elements(updates.shape());
    if (!un) return std::unexpected(un.error());
    if (*un != destinations.size())
        return fail(ErrorCode::invalid_shape, "Update shape does not match indices");

    // Count updates separately from the base contribution to avoid overflow
    // when adding the optional base contribution to an integer count.
    std::vector<std::size_t> counts;
    if (op == ScatterBackwardOp::mean) {
        counts.resize(*n, 0);
        for (auto d : destinations) ++counts[d];
    }
    auto scale = [&](std::size_t d) -> float {
        if (op == ScatterBackwardOp::sum) return 1.0f;
        const double divisor = static_cast<double>(counts[d]) + (include_base ? 1.0 : 0.0);
        return divisor == 0.0 ? 0.0f : static_cast<float>(1.0 / divisor);
    };

    ScatterGradients result;
    if (need_base) {
        auto tensor = Tensor::zeros(DType::f32, base.shape(), max_bytes);
        if (!tensor) return std::unexpected(tensor.error());
        if (include_base) {
            auto out = tensor->view();
            for (std::size_t i = 0; i < *n; ++i) {
                auto g = detail::linear(grad, i);
                if (!g) return std::unexpected(g.error());
                auto w = detail::linear(out, i, *g * scale(i));
                if (!w) return std::unexpected(w.error());
            }
        }
        result.base.emplace(std::move(*tensor));
    }
    if (need_updates) {
        auto tensor = Tensor::zeros(DType::f32, updates.shape(), max_bytes);
        if (!tensor) return std::unexpected(tensor.error());
        auto out = tensor->view();
        for (std::size_t i = 0; i < *un; ++i) {
            auto d = destinations[i];
            auto g = detail::linear(grad, d);
            if (!g) return std::unexpected(g.error());
            auto w = detail::linear(out, i, *g * scale(d));
            if (!w) return std::unexpected(w.error());
        }
        result.updates.emplace(std::move(*tensor));
    }
    return result;
}
} // namespace

Result<ScatterGradients> scatter_reduce_backward(
    TensorView base, std::size_t axis, const Indices& indices,
    TensorView updates, TensorView output_gradient, ScatterBackwardOp op,
    bool include_base, bool need_base, bool need_updates, std::size_t max_bytes) {
    return detail::guard([&]() -> Result<ScatterGradients> {
        auto valid = validate_backward(base, updates, output_gradient, indices, op);
        if (!valid) return std::unexpected(valid.error());
        if (axis >= base.shape().size() || updates.shape().size() != base.shape().size() ||
            indices.shape.size() != 1 || indices.shape[0] != updates.shape()[axis])
            return fail(ErrorCode::invalid_shape, "Axis scatter shapes are incompatible");
        for (std::size_t d = 0; d < base.shape().size(); ++d)
            if (d != axis && updates.shape()[d] != base.shape()[d])
                return fail(ErrorCode::invalid_shape, "Non-axis update extent mismatch");
        for (auto ix : indices.values)
            if (ix < 0 || static_cast<std::uint64_t>(ix) >= base.shape()[axis])
                return fail(ErrorCode::bounds, "Scatter index out of range");
        auto un = elements(updates.shape());
        if (!un) return std::unexpected(un.error());
        std::vector<std::size_t> destinations;
        destinations.reserve(*un);
        for (std::size_t i = 0; i < *un; ++i) {
            auto c = index_from_linear(updates.shape(), i);
            c[axis] = static_cast<std::size_t>(indices.values[c[axis]]);
            destinations.push_back(detail::linear_index(base.shape(), c));
        }
        return backward_run(base, updates, output_gradient, op, include_base,
                            need_base, need_updates, max_bytes, destinations);
    });
}

Result<ScatterGradients> scatter_reduce_backward(
    TensorView base, const Indices& indices, TensorView updates,
    TensorView output_gradient, ScatterBackwardOp op, bool include_base,
    bool need_base, bool need_updates, std::size_t max_bytes) {
    return detail::guard([&]() -> Result<ScatterGradients> {
        auto valid = validate_backward(base, updates, output_gradient, indices, op);
        if (!valid) return std::unexpected(valid.error());
        if (indices.shape != updates.shape())
            return fail(ErrorCode::invalid_shape, "Full indices shape must match updates");
        auto n = elements(base.shape());
        if (!n) return std::unexpected(n.error());
        std::vector<std::size_t> destinations;
        destinations.reserve(indices.values.size());
        for (auto ix : indices.values) {
            if (ix < 0 || static_cast<std::uint64_t>(ix) >= *n)
                return fail(ErrorCode::bounds, "Scatter index out of range");
            destinations.push_back(static_cast<std::size_t>(ix));
        }
        return backward_run(base, updates, output_gradient, op, include_base,
                            need_base, need_updates, max_bytes, destinations);
    });
}
} // namespace cx::tensor
