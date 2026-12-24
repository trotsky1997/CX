// SPDX-License-Identifier: Apache-2.0
#include <cuda_runtime.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <limits>

namespace {
struct Buffers {
    void* input = nullptr;
    void* output = nullptr;
    ~Buffers() {
        if (output) cudaFree(output);
        if (input) cudaFree(input);
    }
    Buffers() = default;
    Buffers(const Buffers&) = delete;
    Buffers& operator=(const Buffers&) = delete;
};

// One thread processes each axis slice. Subtract the maximum before summing
// exponentials and subtract the logarithm of that sum from the shifted input.
__global__ void log_softmax_kernel(const float* input, float* output,
                                  std::size_t slices, std::size_t width,
                                  std::size_t inner) {
    const auto stride = std::size_t(gridDim.x) * blockDim.x;
    for (auto slice = std::size_t(blockIdx.x) * blockDim.x + threadIdx.x;
         slice < slices; slice += stride) {
        const auto base = (slice / inner) * width * inner + slice % inner;
        float maximum = -INFINITY;
        std::size_t positive_infinities = 0;
        bool has_nan = false;
        for (std::size_t k = 0; k < width; ++k) {
            const float value = input[base + k * inner];
            if (isnan(value)) has_nan = true;
            if (value == INFINITY) ++positive_infinities;
            if (value > maximum) maximum = value;
        }
        if (has_nan) {
            for (std::size_t k = 0; k < width; ++k)
                output[base + k * inner] = nanf("");
        } else if (positive_infinities) {
            const float log_probability = static_cast<float>(-log(static_cast<double>(positive_infinities)));
            for (std::size_t k = 0; k < width; ++k) {
                const auto index = base + k * inner;
                output[index] = input[index] == INFINITY ? log_probability : -INFINITY;
            }
        } else if (maximum == -INFINITY) {
            const float log_probability = static_cast<float>(-log(static_cast<double>(width)));
            for (std::size_t k = 0; k < width; ++k)
                output[base + k * inner] = log_probability;
        } else {
            double sum = 0.0;
            for (std::size_t k = 0; k < width; ++k) {
                const double shifted = static_cast<double>(input[base + k * inner]) - maximum;
                sum += exp(shifted);
            }
            const double log_sum = log(sum);
            for (std::size_t k = 0; k < width; ++k) {
                const auto index = base + k * inner;
                const double shifted = static_cast<double>(input[index]) - maximum;
                output[index] = static_cast<float>(shifted - log_sum);
            }
        }
    }
}
} // namespace

extern "C" int cx_tensor_cuda_log_softmax_raw(const void* input, void* output,
        std::size_t outer, std::size_t width, std::size_t inner, std::size_t count,
        char* message, std::size_t capacity) {
    auto fail = [&](const char* text) {
        if (message && capacity) std::snprintf(message, capacity, "%s", text);
        return 1;
    };
    auto report = [&](cudaError_t status, const char* operation) {
        if (status == cudaSuccess) return false;
        if (message && capacity)
            std::snprintf(message, capacity, "%s: %s", operation, cudaGetErrorString(status));
        return true;
    };
    if (!count) return 0;
    if (!input || !output || !outer || !width || !inner)
        return fail("Invalid CUDA log-softmax arguments");
    constexpr auto limit = std::numeric_limits<std::size_t>::max() / sizeof(float);
    if (count > limit || outer > limit / width || outer * width > limit / inner ||
        outer * width * inner != count)
        return fail("CUDA log-softmax byte size overflow");
    const auto bytes = count * sizeof(float);
    int devices = 0;
    if (report(cudaGetDeviceCount(&devices), "cudaGetDeviceCount")) return 1;
    if (!devices) return fail("no CUDA device available");

    Buffers buffers;
    if (report(cudaMalloc(&buffers.input, bytes), "cudaMalloc(input)") ||
        report(cudaMemcpy(buffers.input, input, bytes, cudaMemcpyHostToDevice), "cudaMemcpy(input)") ||
        report(cudaMalloc(&buffers.output, bytes), "cudaMalloc(output)"))
        return 1;

    constexpr unsigned threads = 128;
    const auto slices = outer * inner;
    const auto blocks = static_cast<unsigned>(std::min<std::size_t>(65535, 1 + (slices - 1) / threads));
    log_softmax_kernel<<<blocks, threads>>>(static_cast<const float*>(buffers.input),
        static_cast<float*>(buffers.output), slices, width, inner);
    if (report(cudaGetLastError(), "CUDA kernel launch") ||
        report(cudaDeviceSynchronize(), "CUDA kernel execution") ||
        report(cudaMemcpy(output, buffers.output, bytes, cudaMemcpyDeviceToHost), "cudaMemcpy(output)"))
        return 1;
    return 0;
}
