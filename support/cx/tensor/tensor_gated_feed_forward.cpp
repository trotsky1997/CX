// SPDX-License-Identifier: Apache-2.0
#include "tensor_gated_feed_forward.hpp"
#include "matmul.hpp"
#include "ops.hpp"

#include <limits>

namespace cx::tensor {
namespace {

bool multiply_size(std::size_t a, std::size_t b, std::size_t& result) {
    if (b && a > std::numeric_limits<std::size_t>::max() / b) return false;
    result = a * b;
    return true;
}

} // namespace

Result<Tensor> gated_feed_forward(
    TensorView input, const GatedFeedForwardWeights& weights,
    const GatedFeedForwardOptions& options) {
    if (options.stop_token.stop_requested())
        return std::unexpected(Error{ErrorCode::cancelled, "Gated feed-forward cancelled"});
    if (options.operation != GatedFeedForwardOp::swiglu &&
        options.operation != GatedFeedForwardOp::geglu)
        return std::unexpected(Error{ErrorCode::invalid_data, "Invalid gated activation"});
    if (input.dtype() != DType::f32 || weights.gate.dtype() != DType::f32 ||
        weights.up.dtype() != DType::f32 || weights.down.dtype() != DType::f32)
        return std::unexpected(Error{ErrorCode::invalid_data, "Gated feed-forward requires F32"});

    const auto& x = input.shape();
    const auto& g = weights.gate.shape();
    const auto& u = weights.up.shape();
    const auto& d = weights.down.shape();
    if (x.size() < 2 || g.size() != 2 || u.size() != 2 || d.size() != 2)
        return std::unexpected(Error{ErrorCode::invalid_data, "Invalid gated feed-forward rank"});
    for (auto dim : x)
        if (!dim) return std::unexpected(Error{ErrorCode::invalid_data, "Empty input dimension"});
    const auto hidden = x.back();
    const auto intermediate = g[1];
    if (!intermediate || g[0] != hidden || u[0] != hidden ||
        u[1] != intermediate || d[0] != intermediate || d[1] != hidden)
        return std::unexpected(Error{ErrorCode::invalid_data, "Incompatible gated feed-forward shapes"});

    std::size_t rows = 1, elements = 0, intermediate_bytes = 0, output_bytes = 0;
    for (std::size_t i = 0; i + 1 < x.size(); ++i)
        if (!multiply_size(rows, x[i], rows))
            return std::unexpected(Error{ErrorCode::invalid_data, "Input size overflow"});
    if (!multiply_size(rows, intermediate, elements) ||
        !multiply_size(elements, sizeof(float), intermediate_bytes) ||
        !multiply_size(rows, hidden, elements) ||
        !multiply_size(elements, sizeof(float), output_bytes))
        return std::unexpected(Error{ErrorCode::invalid_data, "Tensor size overflow"});
    if (intermediate_bytes > options.max_workspace_bytes / 4 ||
        output_bytes > options.max_output_bytes)
        return std::unexpected(Error{ErrorCode::invalid_data, "Gated feed-forward byte budget exceeded"});

    auto gate = matmul(input, weights.gate, intermediate_bytes);
    if (!gate) return std::unexpected(gate.error());
    if (options.stop_token.stop_requested())
        return std::unexpected(Error{ErrorCode::cancelled, "Gated feed-forward cancelled"});
    auto up = matmul(input, weights.up, intermediate_bytes);
    if (!up) return std::unexpected(up.error());
    if (options.stop_token.stop_requested())
        return std::unexpected(Error{ErrorCode::cancelled, "Gated feed-forward cancelled"});
    const auto activation = options.operation == GatedFeedForwardOp::swiglu
        ? ActivationOp::silu : ActivationOp::gelu;
    auto activated = activate(gate.value().view(), activation, intermediate_bytes);
    if (!activated) return std::unexpected(activated.error());
    if (options.stop_token.stop_requested())
        return std::unexpected(Error{ErrorCode::cancelled, "Gated feed-forward cancelled"});
    auto product = binary(BinaryOp::mul, activated.value().view(), up.value().view());
    if (!product) return std::unexpected(product.error());
    if (options.stop_token.stop_requested())
        return std::unexpected(Error{ErrorCode::cancelled, "Gated feed-forward cancelled"});
    auto output = matmul(product.value().view(), weights.down, output_bytes);
    if (!output) return std::unexpected(output.error());
    if (options.stop_token.stop_requested())
        return std::unexpected(Error{ErrorCode::cancelled, "Gated feed-forward cancelled"});
    return output;
}

} // namespace cx::tensor
