// SPDX-License-Identifier: Apache-2.0
#include "cuda_dropout_backward.hpp"
#include "cuda_device_access.hpp"

#include <array>
#include <cmath>

extern "C" int cx_tensor_cuda_dropout_backward_device_raw(
    const void*, const void*, void*, std::size_t, float, int, void*, char*, std::size_t);

namespace cx::tensor {

Result<CudaTensor> cuda_dropout_backward(const CudaTensor& upstream,
    const CudaTensor& mask, float rate, CudaStream& stream, std::size_t max_bytes) {
    if (!upstream.valid() || !mask.valid() || !stream.valid() ||
        upstream.device() != mask.device() || upstream.device() != stream.device())
        return std::unexpected(Error{ErrorCode::device, "Invalid CUDA dropout tensor or stream"});
    if (upstream.dtype() != DType::f32 || mask.dtype() != DType::u8)
        return std::unexpected(Error{ErrorCode::dtype, "CUDA dropout backward expects F32 upstream and U8 mask"});
    if (!std::isfinite(rate) || rate < 0.0f || rate >= 1.0f)
        return std::unexpected(Error{ErrorCode::bounds, "dropout rate must be finite and in [0, 1)"});
    if (upstream.shape() != mask.shape())
        return std::unexpected(Error{ErrorCode::invalid_shape, "CUDA dropout backward shape mismatch"});
    auto count = elements(upstream.shape());
    if (!count) return std::unexpected(count.error());
    auto output = CudaTensor::allocate(DType::f32, upstream.shape(), upstream.device(), max_bytes);
    if (!output) return output;
    std::array<char, 512> message{};
    const int status = cx_tensor_cuda_dropout_backward_device_raw(
        CudaDeviceAccess::data(upstream), CudaDeviceAccess::data(mask),
        CudaDeviceAccess::data(*output), *count, rate, upstream.device(),
        CudaDeviceAccess::stream(stream), message.data(), message.size());
    if (status == 2)
        return std::unexpected(Error{ErrorCode::bounds, "dropout mask values must be 0 or 1"});
    if (status)
        return std::unexpected(Error{ErrorCode::device, message.data()});
    return output;
}

} // namespace cx::tensor
