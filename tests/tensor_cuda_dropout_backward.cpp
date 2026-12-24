// SPDX-License-Identifier: Apache-2.0
#include "cx/tensor/cuda_dropout_backward.hpp"
#include "cx/tensor/cuda_device_access.hpp"

#include <cuda_runtime_api.h>
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>

namespace {
using namespace cx::tensor;

int failure(const char* message) {
    std::fprintf(stderr, "%s\n", message);
    return 1;
}
}

int main() {
    using namespace cx::tensor;
    int devices = 0;
    if (cudaGetDeviceCount(&devices) != cudaSuccess || devices == 0) {
        std::puts("SKIP: CUDA device unavailable");
        return 0;
    }
    if (cudaSetDevice(0) != cudaSuccess) return failure("cudaSetDevice failed");
    auto stream = CudaStream::create(0);
    if (!stream) return failure("CUDA stream creation failed");
    auto upstream = CudaTensor::allocate(DType::f32, {4}, 0);
    auto mask = CudaTensor::allocate(DType::u8, {4}, 0);
    if (!upstream || !mask) return failure("CUDA allocation failed");
    const std::array<float, 4> values{1.0f, -2.0f, 3.0f, 4.0f};
    std::array<unsigned char, 4> mask_values{1, 0, 1, 0};
    if (cudaMemcpy(CudaDeviceAccess::data(*upstream), values.data(), sizeof(values), cudaMemcpyHostToDevice) != cudaSuccess ||
        cudaMemcpy(CudaDeviceAccess::data(*mask), mask_values.data(), sizeof(mask_values), cudaMemcpyHostToDevice) != cudaSuccess)
        return failure("CUDA upload failed");
    auto scaled = cuda_dropout_backward(*upstream, *mask, 0.5f, *stream);
    if (!scaled || scaled->dtype() != DType::f32 || scaled->shape() != upstream->shape() || scaled->device() != 0)
        return failure("CUDA dropout backward failed");
    std::array<float, 4> result{};
    if (cudaMemcpy(result.data(), CudaDeviceAccess::data(*scaled), sizeof(result), cudaMemcpyDeviceToHost) != cudaSuccess ||
        result != std::array<float, 4>{2.0f, 0.0f, 6.0f, 0.0f})
        return failure("Incorrect scaled gradient");
    auto inference = cuda_dropout_backward(*upstream, *mask, 0.0f, *stream);
    if (!inference || cudaMemcpy(result.data(), CudaDeviceAccess::data(*inference), sizeof(result), cudaMemcpyDeviceToHost) != cudaSuccess ||
        result != std::array<float, 4>{1.0f, 0.0f, 3.0f, 0.0f})
        return failure("Incorrect zero-rate gradient");
    if (cuda_dropout_backward(*upstream, *mask, -0.1f, *stream) ||
        cuda_dropout_backward(*upstream, *mask, 1.0f, *stream) ||
        cuda_dropout_backward(*upstream, *mask, std::numeric_limits<float>::quiet_NaN(), *stream) ||
        cuda_dropout_backward(*mask, *upstream, 0.5f, *stream))
        return failure("Invalid arguments accepted");
    auto wrong_shape = CudaTensor::allocate(DType::u8, {3}, 0);
    if (!wrong_shape || cuda_dropout_backward(*upstream, *wrong_shape, 0.5f, *stream))
        return failure("Shape mismatch accepted");
    mask_values[2] = 2;
    if (cudaMemcpy(CudaDeviceAccess::data(*mask), mask_values.data(), sizeof(mask_values), cudaMemcpyHostToDevice) != cudaSuccess ||
        cuda_dropout_backward(*upstream, *mask, 0.5f, *stream))
        return failure("Invalid mask accepted");
    return 0;
}
