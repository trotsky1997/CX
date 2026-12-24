#include <cuda_runtime.h>

#include <algorithm>
#include <cstddef>
#include <cstdio>

namespace {
struct Buffers {
    void* lhs = nullptr;
    void* rhs = nullptr;
    void* result = nullptr;
    ~Buffers() {
        if (result) cudaFree(result);
        if (rhs) cudaFree(rhs);
        if (lhs) cudaFree(lhs);
    }
};

__global__ void binary_kernel(const float* lhs, const float* rhs, float* out,
                              std::size_t count, bool scalar_rhs, bool multiply) {
    const auto stride = std::size_t(gridDim.x) * blockDim.x;
    for (auto index = std::size_t(blockIdx.x) * blockDim.x + threadIdx.x;
         index < count; index += stride) {
        const float right = rhs[scalar_rhs ? 0 : index];
        out[index] = multiply ? lhs[index] * right : lhs[index] + right;
    }
}
} // namespace

extern "C" int cx_tensor_cuda_binary_raw(const void* lhs, const void* rhs, void* out,
        std::size_t count, bool scalar_rhs, bool multiply, char* message, std::size_t capacity) {
    if (!count) return 0;
    auto report = [&](cudaError_t status, const char* operation) {
        if (status == cudaSuccess) return false;
        if (capacity) std::snprintf(message, capacity, "%s: %s", operation, cudaGetErrorString(status));
        return true;
    };
    int devices = 0;
    if (report(cudaGetDeviceCount(&devices), "cudaGetDeviceCount")) return 1;
    if (!devices) {
        if (capacity) std::snprintf(message, capacity, "no CUDA device available");
        return 1;
    }
    const auto bytes = count * sizeof(float);
    const auto rhs_bytes = (scalar_rhs ? 1 : count) * sizeof(float);
    Buffers buffers;
    if (report(cudaMalloc(&buffers.lhs, bytes), "cudaMalloc(lhs)") ||
        report(cudaMalloc(&buffers.rhs, rhs_bytes), "cudaMalloc(rhs)") ||
        report(cudaMalloc(&buffers.result, bytes), "cudaMalloc(result)") ||
        report(cudaMemcpy(buffers.lhs, lhs, bytes, cudaMemcpyHostToDevice), "cudaMemcpy(lhs)") ||
        report(cudaMemcpy(buffers.rhs, rhs, rhs_bytes, cudaMemcpyHostToDevice), "cudaMemcpy(rhs)"))
        return 1;

    constexpr unsigned threads = 256;
    const unsigned blocks = static_cast<unsigned>(std::min<std::size_t>(65535, 1 + (count - 1) / threads));
    binary_kernel<<<blocks, threads>>>(static_cast<const float*>(buffers.lhs),
        static_cast<const float*>(buffers.rhs), static_cast<float*>(buffers.result),
        count, scalar_rhs, multiply);
    if (report(cudaGetLastError(), "CUDA kernel launch") ||
        report(cudaDeviceSynchronize(), "CUDA kernel execution") ||
        report(cudaMemcpy(out, buffers.result, bytes, cudaMemcpyDeviceToHost), "cudaMemcpy(result)"))
        return 1;
    return 0;
}
