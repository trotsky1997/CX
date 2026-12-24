// SPDX-License-Identifier: Apache-2.0
#include <cuda_runtime.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <limits>

namespace {
__device__ unsigned long long splitmix64(unsigned long long x) {
    x += 0x9e3779b97f4a7c15ULL;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}

__global__ void forward_kernel(const float* input, float* output,
        unsigned char* mask, std::size_t count, float rate,
        std::uint32_t seed, int training) {
    const std::size_t stride = std::size_t(gridDim.x) * blockDim.x;
    for (std::size_t i = std::size_t(blockIdx.x) * blockDim.x + threadIdx.x;
         i < count; i += stride) {
        const bool keep = !training || rate == 0.0f ||
            (static_cast<double>(splitmix64(static_cast<unsigned long long>(seed) + i) >> 11) *
             (1.0 / 9007199254740992.0)) >= static_cast<double>(rate);
        mask[i] = keep ? 1 : 0;
        output[i] = keep ? (training && rate > 0.0f ? input[i] / (1.0f - rate) : input[i]) : 0.0f;
    }
}

__global__ void backward_kernel(const float* gradient, const unsigned char* mask,
        float* output, std::size_t count, float rate) {
    const std::size_t stride = std::size_t(gridDim.x) * blockDim.x;
    for (std::size_t i = std::size_t(blockIdx.x) * blockDim.x + threadIdx.x;
         i < count; i += stride) {
        output[i] = mask[i] ? (rate > 0.0f ? gradient[i] / (1.0f - rate) : gradient[i]) : 0.0f;
    }
}

struct Resources {
    int previous = -1;
    bool switched = false;
    void* first = nullptr;
    void* second = nullptr;
    void* third = nullptr;
    ~Resources() {
        if (third) cudaFree(third);
        if (second) cudaFree(second);
        if (first) cudaFree(first);
        if (switched) cudaSetDevice(previous);
    }
};

bool check(cudaError_t status, const char* op, char* message, std::size_t capacity) {
    if (status == cudaSuccess) return false;
    if (message && capacity) std::snprintf(message, capacity, "%s: %s", op, cudaGetErrorString(status));
    return true;
}
int fail(const char* reason, char* message, std::size_t capacity) {
    if (message && capacity) std::snprintf(message, capacity, "%s", reason);
    return 1;
}
bool enter_device(int device, Resources& r, char* message, std::size_t capacity) {
    int count = 0;
    if (check(cudaGetDeviceCount(&count), "cudaGetDeviceCount", message, capacity)) return false;
    if (device < 0 || device >= count) {
        fail("CUDA device unavailable or index out of range", message, capacity);
        return false;
    }
    if (check(cudaGetDevice(&r.previous), "cudaGetDevice", message, capacity)) return false;
    if (r.previous != device) {
        if (check(cudaSetDevice(device), "cudaSetDevice", message, capacity)) return false;
        r.switched = true;
    }
    return true;
}
unsigned blocks_for(std::size_t count) {
    return static_cast<unsigned>(std::min<std::size_t>(65535, 1 + (count - 1) / 256));
}
}

extern "C" int cx_tensor_cuda_dropout_raw(const void* input, void* output,
        unsigned char* mask, std::size_t count, float rate, std::uint32_t seed,
        int training, int device, char* message, std::size_t capacity) {
    if (!std::isfinite(rate) || rate < 0.0f || rate >= 1.0f) return fail("invalid dropout rate", message, capacity);
    if (count > std::numeric_limits<std::size_t>::max() / sizeof(float)) return fail("CUDA dropout size overflow", message, capacity);
    Resources r;
    if (!enter_device(device, r, message, capacity)) return 1;
    if (!count) return 0;
    const std::size_t bytes = count * sizeof(float);
    if (check(cudaMalloc(&r.first, bytes), "cudaMalloc(input)", message, capacity) ||
        check(cudaMalloc(&r.second, bytes), "cudaMalloc(output)", message, capacity) ||
        check(cudaMalloc(&r.third, count), "cudaMalloc(mask)", message, capacity) ||
        check(cudaMemcpy(r.first, input, bytes, cudaMemcpyHostToDevice), "cudaMemcpy(upload)", message, capacity)) return 1;
    forward_kernel<<<blocks_for(count), 256>>>(static_cast<const float*>(r.first), static_cast<float*>(r.second), static_cast<unsigned char*>(r.third), count, rate, seed, training);
    if (check(cudaGetLastError(), "CUDA kernel launch", message, capacity) ||
        check(cudaDeviceSynchronize(), "CUDA kernel execution", message, capacity) ||
        check(cudaMemcpy(output, r.second, bytes, cudaMemcpyDeviceToHost), "cudaMemcpy(output)", message, capacity) ||
        check(cudaMemcpy(mask, r.third, count, cudaMemcpyDeviceToHost), "cudaMemcpy(mask)", message, capacity)) return 1;
    return 0;
}

extern "C" int cx_tensor_cuda_dropout_backward_raw(const void* gradient,
        const unsigned char* mask, void* output, std::size_t count,
        float rate, int device, char* message, std::size_t capacity) {
    if (!std::isfinite(rate) || rate < 0.0f || rate >= 1.0f) return fail("invalid dropout rate", message, capacity);
    if (count > std::numeric_limits<std::size_t>::max() / sizeof(float)) return fail("CUDA dropout size overflow", message, capacity);
    Resources r;
    if (!enter_device(device, r, message, capacity)) return 1;
    if (!count) return 0;
    const std::size_t bytes = count * sizeof(float);
    if (check(cudaMalloc(&r.first, bytes), "cudaMalloc(gradient)", message, capacity) ||
        check(cudaMalloc(&r.second, count), "cudaMalloc(mask)", message, capacity) ||
        check(cudaMalloc(&r.third, bytes), "cudaMalloc(output)", message, capacity) ||
        check(cudaMemcpy(r.first, gradient, bytes, cudaMemcpyHostToDevice), "cudaMemcpy(gradient)", message, capacity) ||
        check(cudaMemcpy(r.second, mask, count, cudaMemcpyHostToDevice), "cudaMemcpy(mask)", message, capacity)) return 1;
    backward_kernel<<<blocks_for(count), 256>>>(static_cast<const float*>(r.first), static_cast<const unsigned char*>(r.second), static_cast<float*>(r.third), count, rate);
    if (check(cudaGetLastError(), "CUDA kernel launch", message, capacity) ||
        check(cudaDeviceSynchronize(), "CUDA kernel execution", message, capacity) ||
        check(cudaMemcpy(output, r.third, bytes, cudaMemcpyDeviceToHost), "cudaMemcpy(output)", message, capacity)) return 1;
    return 0;
}
