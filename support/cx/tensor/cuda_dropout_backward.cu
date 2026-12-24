// SPDX-License-Identifier: Apache-2.0
#include <cuda_runtime.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <limits>

namespace {

__global__ void dropout_backward_kernel(const float* upstream,
    const unsigned char* mask, float* output, std::size_t count, float rate,
    int* invalid_mask) {
    const std::size_t stride = std::size_t(gridDim.x) * blockDim.x;
    for (std::size_t i = std::size_t(blockIdx.x) * blockDim.x + threadIdx.x;
         i < count; i += stride) {
        const unsigned char keep = mask[i];
        if (keep > 1) {
            atomicExch(invalid_mask, 1);
            output[i] = 0.0f;
        } else {
            output[i] = keep ? (rate > 0.0f ? upstream[i] / (1.0f - rate) : upstream[i]) : 0.0f;
        }
    }
}

bool failed(cudaError_t status, const char* operation, char* message, std::size_t capacity) {
    if (status == cudaSuccess) return false;
    if (message && capacity)
        std::snprintf(message, capacity, "%s: %s", operation, cudaGetErrorString(status));
    return true;
}

struct Resources {
    int previous = -1;
    bool switched = false;
    int* invalid = nullptr;
    ~Resources() {
        if (invalid) cudaFree(invalid);
        if (switched) cudaSetDevice(previous);
    }
};

} // namespace

// Status 2 denotes an invalid mask. All other nonzero statuses denote errors.
extern "C" int cx_tensor_cuda_dropout_backward_device_raw(
    const void* upstream, const void* mask, void* output, std::size_t count,
    float rate, int device, void* stream_handle, char* message, std::size_t capacity) {
    if (!std::isfinite(rate) || rate < 0.0f || rate >= 1.0f ||
        count > std::numeric_limits<std::size_t>::max() / sizeof(float) ||
        (count && (!upstream || !mask || !output))) {
        if (message && capacity) std::snprintf(message, capacity, "Invalid CUDA dropout backward arguments");
        return 1;
    }
    Resources resources;
    int devices = 0;
    if (failed(cudaGetDeviceCount(&devices), "cudaGetDeviceCount", message, capacity)) return 1;
    if (device < 0 || device >= devices) {
        if (message && capacity) std::snprintf(message, capacity, "Invalid CUDA device");
        return 1;
    }
    if (failed(cudaGetDevice(&resources.previous), "cudaGetDevice", message, capacity)) return 1;
    if (resources.previous != device) {
        if (failed(cudaSetDevice(device), "cudaSetDevice", message, capacity)) return 1;
        resources.switched = true;
    }
    if (!count) return 0;
    const auto stream = static_cast<cudaStream_t>(stream_handle);
    if (failed(cudaMalloc(reinterpret_cast<void**>(&resources.invalid), sizeof(int)),
               "cudaMalloc(mask status)", message, capacity)) return 1;
    if (failed(cudaMemsetAsync(resources.invalid, 0, sizeof(int), stream),
               "cudaMemsetAsync(mask status)", message, capacity)) return 1;
    const unsigned blocks = static_cast<unsigned>(std::min<std::size_t>(65535, 1 + (count - 1) / 256));
    dropout_backward_kernel<<<blocks, 256, 0, stream>>>(
        static_cast<const float*>(upstream), static_cast<const unsigned char*>(mask),
        static_cast<float*>(output), count, rate, resources.invalid);
    if (failed(cudaGetLastError(), "CUDA dropout backward launch", message, capacity)) return 1;
    int invalid = 0;
    if (failed(cudaMemcpyAsync(&invalid, resources.invalid, sizeof(int), cudaMemcpyDeviceToHost, stream),
               "cudaMemcpyAsync(mask status)", message, capacity)) {
        cudaStreamSynchronize(stream);
        return 1;
    }
    if (failed(cudaStreamSynchronize(stream), "CUDA dropout backward execution", message, capacity)) return 1;
    return invalid ? 2 : 0;
}
