// SPDX-License-Identifier: Apache-2.0
#include <cuda_runtime.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <limits>

namespace {
__global__ void rmsnorm_backward_kernel(const float* input, const float* upstream,
                                        float* output, std::size_t rows,
                                        std::size_t width, float epsilon) {
    const auto step = std::size_t(gridDim.x) * blockDim.x;
    for (auto row = std::size_t(blockIdx.x) * blockDim.x + threadIdx.x;
         row < rows; row += step) {
        const auto base = row * width;
        double squares = 0.0;
        for (std::size_t k = 0; k < width; ++k) {
            const double x = input[base + k];
            squares += x * x;
        }
        const double inverse = 1.0 / sqrt(squares / static_cast<double>(width) + static_cast<double>(epsilon));
        double sum_dy_xhat = 0.0;
        for (std::size_t k = 0; k < width; ++k) {
            const double xhat = static_cast<double>(input[base + k]) * inverse;
            sum_dy_xhat += static_cast<double>(upstream[base + k]) * xhat;
        }
        for (std::size_t k = 0; k < width; ++k) {
            const double xhat = static_cast<double>(input[base + k]) * inverse;
            output[base + k] = static_cast<float>(inverse *
                (static_cast<double>(upstream[base + k]) -
                 xhat * sum_dy_xhat / static_cast<double>(width)));
        }
    }
}

bool report(cudaError_t status, const char* operation, char* message,
            std::size_t capacity) {
    if (status == cudaSuccess) return false;
    if (capacity) std::snprintf(message, capacity, "%s: %s", operation,
                                cudaGetErrorString(status));
    return true;
}
} // namespace

extern "C" int cx_tensor_cuda_rmsnorm_backward_device_raw(
    const void* input, const void* upstream, void* output,
    std::size_t rows, std::size_t width, float epsilon, int device,
    void* stream_handle, char* message, std::size_t capacity) {
    if (!std::isfinite(epsilon) || epsilon <= 0.0f) {
        if (capacity) std::snprintf(message, capacity, "%s", "Invalid CUDA RMS normalization epsilon");
        return 1;
    }
    if (!rows) return 0;
    if (!width || !input || !upstream || !output || !stream_handle) {
        if (capacity) std::snprintf(message, capacity, "%s", "Invalid CUDA RMS normalization backward arguments");
        return 1;
    }
    constexpr auto limit = std::numeric_limits<std::size_t>::max() / sizeof(float);
    if (rows > limit / width) {
        if (capacity) std::snprintf(message, capacity, "%s", "CUDA RMS normalization backward byte size overflow");
        return 1;
    }
    if (report(cudaSetDevice(device), "cudaSetDevice", message, capacity)) return 1;

    constexpr unsigned threads = 256;
    const auto blocks = static_cast<unsigned>(std::min<std::size_t>(
        65535, 1 + (rows - 1) / threads));
    auto stream = static_cast<cudaStream_t>(stream_handle);
    rmsnorm_backward_kernel<<<blocks, threads, 0, stream>>>(
        static_cast<const float*>(input), static_cast<const float*>(upstream),
        static_cast<float*>(output), rows, width, epsilon);
    if (report(cudaGetLastError(), "CUDA kernel launch", message, capacity) ||
        report(cudaStreamSynchronize(stream), "CUDA kernel execution", message, capacity))
        return 1;
    return 0;
}
