// SPDX-License-Identifier: Apache-2.0
#include "cuda_log_softmax.hpp"

#include <array>
#include <limits>

extern "C" int cx_tensor_cuda_log_softmax_raw(const void*, void*, std::size_t,
    std::size_t, std::size_t, std::size_t, char*, std::size_t);

namespace cx::tensor {

Result<Tensor> cuda_log_softmax(TensorView input, std::size_t axis) {
    if (input.dtype() != DType::f32)
        return std::unexpected(Error{ErrorCode::dtype, "CUDA log-softmax expects F32"});
    const auto& shape = input.shape();
    if (axis >= shape.size())
        return std::unexpected(Error{ErrorCode::invalid_axis, "Log-softmax axis is outside the rank"});

    auto count = elements(shape);
    if (!count) return std::unexpected(count.error());
    constexpr auto limit = std::numeric_limits<std::size_t>::max() / sizeof(float);
    if (*count > limit)
        return std::unexpected(Error{ErrorCode::overflow, "CUDA log-softmax byte size overflow"});

    const auto width = shape[axis];
    std::size_t outer = 1;
    std::size_t inner = 1;
    if (*count) {
        for (std::size_t i = 0; i < axis; ++i) {
            if (outer > std::numeric_limits<std::size_t>::max() / shape[i])
                return std::unexpected(Error{ErrorCode::overflow, "CUDA log-softmax stride overflow"});
            outer *= shape[i];
        }
        for (std::size_t i = axis + 1; i < shape.size(); ++i) {
            if (inner > std::numeric_limits<std::size_t>::max() / shape[i])
                return std::unexpected(Error{ErrorCode::overflow, "CUDA log-softmax stride overflow"});
            inner *= shape[i];
        }
    }

    auto packed = pack(input);
    if (!packed) return std::unexpected(packed.error());
    auto output = Tensor::allocate(DType::f32, shape);
    if (!output || !*count) return output;

    std::array<char, 512> message{};
    if (cx_tensor_cuda_log_softmax_raw(packed->view().storage.data(),
            output->view().storage.data(), outer, width, inner, *count,
            message.data(), message.size()))
        return std::unexpected(Error{ErrorCode::device, message.data()});
    return output;
}

} // namespace cx::tensor
