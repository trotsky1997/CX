// SPDX-License-Identifier: Apache-2.0
#include <cuda_runtime.h>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>

namespace {

__global__ void log_softmax_backward_kernel(
    const float* y, const float* dy, float* dx,
    std::size_t slices, std::size_t width, std::size_t inner) {
    const auto stride = std::size_t(gridDim.x) * blockDim.x;
    for (auto slice = std::size_t(blockIdx.x) * blockDim.x + threadIdx.x;
         slice < slices; slice += stride) {
        const auto base = (slice / inner) * width * inner + slice % inner;
        double sum = 0.0;
        for (std::size_t k = 0; k < width; ++k)
            sum += static_cast<double>(dy[base + k * inner]);
        for (std::size_t k = 0; k < width; ++k) {
            const auto i = base + k * inner;
            dx[i] = static_cast<float>(static_cast<double>(dy[i]) -
                                      exp(static_cast<double>(y[i])) * sum);
        }
    }
}

struct DeviceScope {
    int previous = -1;
    bool changed = false;
    ~DeviceScope() { if (changed) cudaSetDevice(previous); }
};

} // namespace

extern "C" int cx_tensor_cuda_log_softmax_backward_raw(
    const void* y, const void* dy, void* dx, std::size_t slices,
    std::size_t width, std::size_t inner, int device, void* stream,
    char* message, std::size_t capacity) {
    auto report = [&](cudaError_t status, const char* operation) {
        if (status == cudaSuccess) return false;
        if (message && capacity)
            std::snprintf(message, capacity, "%s: %s", operation, cudaGetErrorString(status));
        return true;
    };
    DeviceScope scope;
    if (report(cudaGetDevice(&scope.previous), "cudaGetDevice")) return 1;
    if (scope.previous != device) {
        if (report(cudaSetDevice(device), "cudaSetDevice")) return 1;
        scope.changed = true;
    }
    if (slices == 0) return 0;
    constexpr unsigned threads = 128;
    const auto blocks = static_cast<unsigned>(std::min<std::size_t>(65535, 1 + (slices - 1) / threads));
    log_softmax_backward_kernel<<<blocks, threads, 0, static_cast<cudaStream_t>(stream)>>>(
        static_cast<const float*>(y), static_cast<const float*>(dy), static_cast<float*>(dx),
        slices, width, inner);
    return report(cudaGetLastError(), "CUDA log-softmax backward launch") ? 1 : 0;
}
