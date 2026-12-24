// SPDX-License-Identifier: Apache-2.0
#include "cuda_rmsnorm_backward.hpp"
#include "cuda_device_access.hpp"

#include <array>
#include <cmath>

extern "C" int cx_tensor_cuda_rmsnorm_backward_device_raw(
    const void*, const void*, void*, std::size_t, std::size_t, float,
    int, void*, char*, std::size_t);

namespace cx::tensor {
Result<CudaTensor> cuda_rms_norm_backward(const CudaTensor& input,
                                          const CudaTensor& upstream,
                                          float epsilon,
                                          CudaStream& stream,
                                          std::size_t max_bytes) {
    if (!input.valid() || !upstream.valid() || !stream.valid() ||
        input.device() != upstream.device() || input.device() != stream.device())
        return std::unexpected(Error{ErrorCode::device, "Invalid CUDA RMS normalization tensor or stream"});
    if (input.dtype() != DType::f32 || upstream.dtype() != DType::f32)
        return std::unexpected(Error{ErrorCode::dtype, "CUDA RMS normalization backward expects F32"});
    if (input.shape() != upstream.shape())
        return std::unexpected(Error{ErrorCode::invalid_shape, "CUDA RMS normalization backward shape mismatch"});
    if (!std::isfinite(epsilon) || epsilon <= 0.0f)
        return std::unexpected(Error{ErrorCode::invalid_data, "CUDA RMS normalization epsilon must be finite and positive"});

    const auto& shape = input.shape();
    if (shape.empty())
        return std::unexpected(Error{ErrorCode::invalid_shape, "CUDA RMS normalization requires a last axis"});
    const std::size_t width = shape.back();
    auto count = elements(shape);
    if (!count) return std::unexpected(count.error());
    if (width != 0 && *count % width != 0)
        return std::unexpected(Error{ErrorCode::invalid_shape, "Invalid CUDA RMS normalization vector shape"});

    auto output = CudaTensor::allocate(DType::f32, shape, input.device(), max_bytes);
    if (!output) return output;
    const std::size_t rows = width == 0 ? 0 : *count / width;
    if (rows == 0 || width == 0) return output;

    std::array<char, 512> message{};
    if (cx_tensor_cuda_rmsnorm_backward_device_raw(
            CudaDeviceAccess::data(input), CudaDeviceAccess::data(upstream),
            CudaDeviceAccess::data(*output), rows, width, epsilon,
            input.device(), CudaDeviceAccess::stream(stream),
            message.data(), message.size()))
        return std::unexpected(Error{ErrorCode::device, message.data()});
    return output;
}
} // namespace cx::tensor
