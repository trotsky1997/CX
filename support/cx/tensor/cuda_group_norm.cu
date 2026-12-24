// SPDX-License-Identifier: Apache-2.0
#include <cuda_runtime.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <limits>

namespace {

struct DeviceBuffers {
    void* input = nullptr;
    void* scale = nullptr;
    void* bias = nullptr;
    void* output = nullptr;
    void* invalid = nullptr;
    DeviceBuffers() = default;
    DeviceBuffers(const DeviceBuffers&) = delete;
    DeviceBuffers& operator=(const DeviceBuffers&) = delete;
    ~DeviceBuffers() {
        if (invalid) cudaFree(invalid);
        if (output) cudaFree(output);
        if (bias) cudaFree(bias);
        if (scale) cudaFree(scale);
        if (input) cudaFree(input);
    }
};

// A block computes one sample/group at a time. Thread zero computes Welford
// statistics in double precision. Threads then apply the affine transform
// across the group's contiguous NCHW elements.
__global__ void group_norm_kernel(const float* input, const float* scale,
        const float* bias, float* output, std::size_t total_groups,
        std::size_t groups, std::size_t channels_per_group,
        std::size_t spatial, float epsilon, int* invalid) {
    __shared__ double mean;
    __shared__ double denominator;
    const std::size_t width = channels_per_group * spatial;
    for (std::size_t group = blockIdx.x; group < total_groups; group += gridDim.x) {
        const std::size_t base = group * width;
        if (threadIdx.x == 0) {
            double m = 0.0;
            double m2 = 0.0;
            for (std::size_t i = 0; i < width; ++i) {
                const double x = input[base + i];
                const double delta = x - m;
                m += delta / static_cast<double>(i + 1);
                m2 += delta * (x - m);
            }
            const double variance = m2 / static_cast<double>(width);
            mean = m;
            denominator = sqrt(variance + static_cast<double>(epsilon));
            if (denominator == 0.0) atomicExch(invalid, 1);
        }
        __syncthreads();
        if (denominator != 0.0) {
            const std::size_t first_channel = (group % groups) * channels_per_group;
            for (std::size_t i = threadIdx.x; i < width; i += blockDim.x) {
                const std::size_t channel = first_channel + i / spatial;
                const double normalized = (static_cast<double>(input[base + i]) - mean) / denominator;
                output[base + i] = static_cast<float>(normalized * static_cast<double>(scale[channel]) +
                                                      static_cast<double>(bias[channel]));
            }
        }
        // Protect shared statistics before this block advances to another group.
        __syncthreads();
    }
}

} // namespace

extern "C" int cx_tensor_cuda_group_norm_raw(const void* input, const void* scale,
        const void* bias, void* output, std::size_t n, std::size_t c,
        std::size_t spatial, std::size_t groups, float epsilon,
        char* message, std::size_t capacity) {
    auto fail = [&](const char* text, int code = 1) {
        if (message && capacity) std::snprintf(message, capacity, "%s", text);
        return code;
    };
    auto report = [&](cudaError_t status, const char* operation) {
        if (status == cudaSuccess) return false;
        if (message && capacity)
            std::snprintf(message, capacity, "%s: %s", operation, cudaGetErrorString(status));
        return true;
    };
    if (!std::isfinite(epsilon) || epsilon < 0 || !c || !groups || c % groups)
        return fail("Invalid CUDA group normalization arguments");
    if (!n || !spatial) return 0;
    if (!input || !scale || !bias || !output)
        return fail("Null CUDA group normalization buffer");
    constexpr auto limit = std::numeric_limits<std::size_t>::max() / sizeof(float);
    if (c > limit / spatial || n > limit / (c * spatial))
        return fail("CUDA group normalization byte size overflow");
    const std::size_t bytes = n * c * spatial * sizeof(float);
    const std::size_t parameter_bytes = c * sizeof(float);
    const std::size_t total_groups = n * groups;

    int devices = 0;
    if (report(cudaGetDeviceCount(&devices), "cudaGetDeviceCount")) return 1;
    if (!devices) return fail("No CUDA device available");

    DeviceBuffers buffers;
    if (report(cudaMalloc(&buffers.input, bytes), "cudaMalloc(input)") ||
        report(cudaMalloc(&buffers.scale, parameter_bytes), "cudaMalloc(scale)") ||
        report(cudaMalloc(&buffers.bias, parameter_bytes), "cudaMalloc(bias)") ||
        report(cudaMalloc(&buffers.output, bytes), "cudaMalloc(output)") ||
        report(cudaMalloc(&buffers.invalid, sizeof(int)), "cudaMalloc(invalid)") ||
        report(cudaMemcpy(buffers.input, input, bytes, cudaMemcpyHostToDevice), "cudaMemcpy(input)") ||
        report(cudaMemcpy(buffers.scale, scale, parameter_bytes, cudaMemcpyHostToDevice), "cudaMemcpy(scale)") ||
        report(cudaMemcpy(buffers.bias, bias, parameter_bytes, cudaMemcpyHostToDevice), "cudaMemcpy(bias)") ||
        report(cudaMemset(buffers.invalid, 0, sizeof(int)), "cudaMemset(invalid)")) return 1;

    constexpr unsigned threads = 256;
    const auto blocks = static_cast<unsigned>(std::min<std::size_t>(65535, total_groups));
    group_norm_kernel<<<blocks, threads>>>(static_cast<const float*>(buffers.input),
        static_cast<const float*>(buffers.scale), static_cast<const float*>(buffers.bias),
        static_cast<float*>(buffers.output), total_groups, groups, c / groups,
        spatial, epsilon, static_cast<int*>(buffers.invalid));
    int invalid = 0;
    if (report(cudaGetLastError(), "CUDA group normalization kernel launch") ||
        report(cudaMemcpy(&invalid, buffers.invalid, sizeof(int), cudaMemcpyDeviceToHost),
               "cudaMemcpy(invalid)")) return 1;
    if (invalid) return fail("Zero group variance requires positive epsilon", 2);
    if (report(cudaMemcpy(output, buffers.output, bytes, cudaMemcpyDeviceToHost), "cudaMemcpy(output)")) return 1;
    return 0;
}
