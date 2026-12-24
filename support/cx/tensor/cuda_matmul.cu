#include <cuda_runtime.h>

#include <algorithm>
#include <cstddef>
#include <cstdio>

namespace {
struct DeviceBuffers {
    void* lhs = nullptr;
    void* rhs = nullptr;
    void* output = nullptr;
    ~DeviceBuffers() {
        if (output) cudaFree(output);
        if (rhs) cudaFree(rhs);
        if (lhs) cudaFree(lhs);
    }
};

__global__ void matmul_kernel(const float* lhs, const float* rhs, float* output,
                              std::size_t m, std::size_t k, std::size_t n,
                              std::size_t count) {
    const auto index = std::size_t(blockIdx.x) * blockDim.x + threadIdx.x;
    if (index >= count) return;
    const auto row = index / n;
    const auto column = index % n;
    float sum = 0.0f;
    for (std::size_t inner = 0; inner < k; ++inner)
        sum += lhs[row * k + inner] * rhs[inner * n + column];
    output[index] = sum;
}
} // namespace

extern "C" int cx_tensor_cuda_matmul_raw(const void* lhs, const void* rhs,
        void* output, std::size_t m, std::size_t k, std::size_t n,
        char* message, std::size_t capacity) {
    const auto count = m * n;
    if (!count || !k) return 0;
    auto report = [&](cudaError_t status, const char* operation) {
        if (status == cudaSuccess) return false;
        if (capacity) std::snprintf(message, capacity, "%s: %s", operation,
                                    cudaGetErrorString(status));
        return true;
    };
    int devices = 0;
    if (report(cudaGetDeviceCount(&devices), "cudaGetDeviceCount")) return 1;
    if (!devices) {
        if (capacity) std::snprintf(message, capacity, "no CUDA device available");
        return 1;
    }

    const auto lhs_bytes = m * k * sizeof(float);
    const auto rhs_bytes = k * n * sizeof(float);
    const auto output_bytes = count * sizeof(float);
    DeviceBuffers buffers;
    if (report(cudaMalloc(&buffers.lhs, lhs_bytes), "cudaMalloc(lhs)") ||
        report(cudaMalloc(&buffers.rhs, rhs_bytes), "cudaMalloc(rhs)") ||
        report(cudaMalloc(&buffers.output, output_bytes), "cudaMalloc(output)") ||
        report(cudaMemcpy(buffers.lhs, lhs, lhs_bytes, cudaMemcpyHostToDevice), "cudaMemcpy(lhs)") ||
        report(cudaMemcpy(buffers.rhs, rhs, rhs_bytes, cudaMemcpyHostToDevice), "cudaMemcpy(rhs)"))
        return 1;

    constexpr unsigned threads = 256;
    const auto block_count = std::min<std::size_t>(65535, 1 + (count - 1) / threads);
    matmul_kernel<<<static_cast<unsigned>(block_count), threads>>>(
        static_cast<const float*>(buffers.lhs), static_cast<const float*>(buffers.rhs),
        static_cast<float*>(buffers.output), m, k, n, count);
    if (report(cudaGetLastError(), "CUDA kernel launch") ||
        report(cudaDeviceSynchronize(), "CUDA kernel execution") ||
        report(cudaMemcpy(output, buffers.output, output_bytes, cudaMemcpyDeviceToHost),
               "cudaMemcpy(output)"))
        return 1;
    return 0;
}
