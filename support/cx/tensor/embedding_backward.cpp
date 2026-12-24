#include "embedding_backward.hpp"

#include <utility>

namespace cx::tensor {

Result<Tensor> embedding_backward(const Indices& indices,
                                  TensorView output_gradient,
                                  std::size_t num_embeddings,
                                  std::optional<std::int64_t> padding_idx,
                                  std::size_t max_bytes) {
    if (output_gradient.dtype() != DType::f32) {
        return std::unexpected(Error{ErrorCode::dtype, "embedding gradient must be F32"});
    }
    if (indices.shape.size() >= max_rank ||
        output_gradient.shape().size() != indices.shape.size() + 1) {
        return std::unexpected(Error{ErrorCode::invalid_shape, "embedding gradient rank must be index rank plus one"});
    }
    for (std::size_t axis = 0; axis < indices.shape.size(); ++axis) {
        if (output_gradient.shape()[axis] != indices.shape[axis]) {
            return std::unexpected(Error{ErrorCode::incompatible_shape, "embedding gradient token dimensions do not match indices"});
        }
    }
    auto count = elements(indices.shape);
    if (!count) return std::unexpected(count.error());
    if (*count != indices.values.size()) {
        return std::unexpected(Error{ErrorCode::invalid_shape, "index count does not match index shape"});
    }
    auto valid_index = [num_embeddings](std::int64_t index) {
        return index >= 0 && std::cmp_less(index, num_embeddings);
    };
    if (padding_idx && !valid_index(*padding_idx)) {
        return std::unexpected(Error{ErrorCode::index, "padding index is outside the embedding table"});
    }
    for (auto index : indices.values) {
        if (!valid_index(index)) {
            return std::unexpected(Error{ErrorCode::index, "token index is outside the embedding table"});
        }
    }
    auto bytes = required_bytes(output_gradient.layout);
    if (!bytes) return std::unexpected(bytes.error());
    if (*bytes > output_gradient.storage.size()) {
        return std::unexpected(Error{ErrorCode::bounds, "embedding gradient layout exceeds storage"});
    }

    const std::size_t width = output_gradient.shape().back();
    auto result = Tensor::zeros(DType::f32, Shape{num_embeddings, width}, max_bytes);
    if (!result) return std::unexpected(result.error());
    auto destination = result->view();
    for (std::size_t token = 0; token < *count; ++token) {
        const auto row = indices.values[token];
        if (padding_idx && row == *padding_idx) continue;
        Shape source_index = index_from_linear(indices.shape, token);
        source_index.push_back(0);
        Shape destination_index{static_cast<std::size_t>(row), 0};
        for (std::size_t column = 0; column < width; ++column) {
            source_index.back() = column;
            destination_index.back() = column;
            auto contribution = read_f32(output_gradient, source_index);
            if (!contribution) return std::unexpected(contribution.error());
            auto previous = read_f32(static_cast<TensorView>(destination), destination_index);
            if (!previous) return std::unexpected(previous.error());
            auto written = write_f32(destination, destination_index, *previous + *contribution);
            if (!written) return std::unexpected(written.error());
        }
    }
    return std::move(*result);
}

} // namespace cx::tensor
