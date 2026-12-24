// SPDX-License-Identifier: Apache-2.0
#include "cuda_reduce.hpp"

#include <array>
#include <limits>

extern "C" int cx_tensor_cuda_reduce_raw(const void*, void*, std::size_t,
    std::size_t, std::size_t, unsigned, char*, std::size_t);

namespace cx::tensor {

Result<Tensor> cuda_reduce(TensorView input, ReduceOp op,
                           std::optional<std::size_t> axis, bool keep_dims) {
    if (input.dtype() != DType::f32)
        return std::unexpected(Error{ErrorCode::dtype, "CUDA reduction expects F32"});
    if (op != ReduceOp::sum && op != ReduceOp::mean &&
        op != ReduceOp::maximum && op != ReduceOp::minimum)
        return std::unexpected(Error{ErrorCode::unsupported, "Unknown reduction operator"});
    const auto& shape = input.shape();
    if (axis && *axis >= shape.size())
        return std::unexpected(Error{ErrorCode::invalid_axis, "Reduction axis is outside the rank"});

    Shape output_shape;
    if (axis) {
        output_shape = shape;
        if (keep_dims) output_shape[*axis] = 1;
        else output_shape.erase(output_shape.begin() + *axis);
    } else if (keep_dims) {
        output_shape.assign(shape.size(), 1);
    }
    auto source_count = elements(shape);
    if (!source_count) return std::unexpected(source_count.error());
    auto count = elements(output_shape);
    if (!count) return std::unexpected(count.error());
    constexpr auto limit = std::numeric_limits<std::size_t>::max() / sizeof(float);
    if (*source_count > limit || *count > limit)
        return std::unexpected(Error{ErrorCode::overflow, "CUDA reduction byte size overflow"});
    const auto width = axis ? shape[*axis] : *source_count;
    if (!width && *count && op != ReduceOp::sum)
        return std::unexpected(Error{ErrorCode::invalid_shape, "Non-sum reduction has an empty group"});

    // For an axis reduction, each group is separated internally by the
    // product of the extents following the axis in packed row-major order.
    std::size_t inner = 1;
    if (axis && *count && width) {
        for (std::size_t i = *axis + 1; i < shape.size(); ++i) {
            if (shape[i] && inner > std::numeric_limits<std::size_t>::max() / shape[i])
                return std::unexpected(Error{ErrorCode::overflow, "CUDA reduction stride overflow"});
            inner *= shape[i];
        }
    }
    auto packed = pack(input);
    if (!packed) return std::unexpected(packed.error());
    auto output = Tensor::allocate(DType::f32, output_shape);
    if (!output || !*count) return output;

    unsigned operation = 0;
    switch (op) {
    case ReduceOp::sum: operation = 0; break;
    case ReduceOp::mean: operation = 1; break;
    case ReduceOp::maximum: operation = 2; break;
    case ReduceOp::minimum: operation = 3; break;
    }
    std::array<char, 512> message{};
    if (cx_tensor_cuda_reduce_raw(packed->view().storage.data(), output->view().storage.data(),
                                  *count, width, inner, operation, message.data(), message.size()))
        return std::unexpected(Error{ErrorCode::device, message.data()});
    return output;
}

} // namespace cx::tensor
