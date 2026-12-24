// SPDX-License-Identifier: Apache-2.0
#include "cuda_log_softmax_backward.hpp"
#include "cuda_device_access.hpp"
#include <array>

extern "C" int cx_tensor_cuda_log_softmax_backward_raw(
    const void*, const void*, void*, std::size_t, std::size_t, std::size_t,
    int, void*, char*, std::size_t);

namespace cx::tensor {

Result<CudaTensor> cuda_log_softmax_backward(
    const CudaTensor& log_probabilities, const CudaTensor& upstream,
    std::size_t axis, CudaStream& stream, std::size_t max_bytes) {
    if (!log_probabilities.valid() || !upstream.valid() || !stream.valid() ||
        log_probabilities.device() != upstream.device() ||
        log_probabilities.device() != stream.device())
        return std::unexpected(Error{ErrorCode::device, "Invalid CUDA tensors or stream"});
    if (log_probabilities.dtype() != DType::f32 || upstream.dtype() != DType::f32)
        return std::unexpected(Error{ErrorCode::dtype, "CUDA log-softmax backward expects F32"});
    const auto& shape = log_probabilities.shape();
    if (shape != upstream.shape())
        return std::unexpected(Error{ErrorCode::invalid_shape, "Log-softmax gradient shape mismatch"});
    if (axis >= shape.size())
        return std::unexpected(Error{ErrorCode::invalid_axis, "Log-softmax backward axis is outside rank"});
    auto count = elements(shape);
    if (!count) return std::unexpected(count.error());
    auto output = CudaTensor::allocate(DType::f32, shape, log_probabilities.device(), max_bytes);
    if (!output || *count == 0) return output;

    std::size_t inner = 1;
    for (std::size_t i = axis + 1; i < shape.size(); ++i)
        inner *= shape[i];
    const auto width = shape[axis];
    const auto slices = *count / width;
    std::array<char, 512> message{};
    if (cx_tensor_cuda_log_softmax_backward_raw(
            CudaDeviceAccess::data(log_probabilities), CudaDeviceAccess::data(upstream),
            CudaDeviceAccess::data(*output), slices, width, inner,
            log_probabilities.device(), CudaDeviceAccess::stream(stream),
            message.data(), message.size()))
        return std::unexpected(Error{ErrorCode::device, message.data()});
    return output;
}

} // namespace cx::tensor
