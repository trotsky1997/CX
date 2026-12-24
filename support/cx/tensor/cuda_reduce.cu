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

// One thread computes one output group in logical row-major order.
__global__ void reduce_kernel(const float* input, float* output, std::size_t count,
                              std::size_t width, std::size_t inner, unsigned op) {
    const auto stride = std::size_t(gridDim.x) * blockDim.x;
    for (auto group = std::size_t(blockIdx.x) * blockDim.x + threadIdx.x;
         group < count; group += stride) {
        double sum = 0.0;
        float extremum = op == 2 ? -INFINITY : INFINITY;
        bool has_nan = false;
        if (width) {
            const auto base = (group / inner) * width * inner + group % inner;
            for (std::size_t k = 0; k < width; ++k) {
                const float value = input[base + k * inner];
                if (isnan(value)) {
                    has_nan = true;
                } else if (op < 2) {
                    sum += static_cast<double>(value);
                } else if (op == 2) {
                    extremum = fmaxf(extremum, value);
                } else {
                    extremum = fminf(extremum, value);
                }
            }
        }
        output[group] = has_nan ? nanf("") :
            op == 0 ? static_cast<float>(sum) :
            op == 1 ? static_cast<float>(sum / static_cast<double>(width)) : extremum;
    }
}
} // namespace

extern "C" int cx_tensor_cuda_reduce_raw(const void* input, void* output,
        std::size_t count, std::size_t width, std::size_t inner, unsigned op,
        char* message, std::size_t capacity) {
    auto fail = [&](const char* text) {
        if (capacity) std::snprintf(message, capacity, "%s", text);
        return 1;
    };
    auto report = [&](cudaError_t status, const char* operation) {
        if (status == cudaSuccess) return false;
        if (capacity) std::snprintf(message, capacity, "%s: %s", operation, cudaGetErrorString(status));
        return true;
    };
    if (!count) return 0;
    if (op > 3 || !inner || (!width && op != 0)) return fail("Invalid CUDA reduction arguments");
    const auto limit = std::numeric_limits<std::size_t>::max() / sizeof(float);
    if (count > limit || (width && count > limit / width))
        return fail("CUDA reduction byte size overflow");
    const auto input_bytes = count * width * sizeof(float);
    const auto output_bytes = count * sizeof(float);
    int devices = 0;
    if (report(cudaGetDeviceCount(&devices), "cudaGetDeviceCount")) return 1;
    if (!devices) return fail("no CUDA device available");

    Buffers buffers;
    if (input_bytes &&
        (report(cudaMalloc(&buffers.input, input_bytes), "cudaMalloc(input)") ||
         report(cudaMemcpy(buffers.input, input, input_bytes, cudaMemcpyHostToDevice), "cudaMemcpy(input)")))
        return 1;
    if (report(cudaMalloc(&buffers.output, output_bytes), "cudaMalloc(output)")) return 1;

    constexpr unsigned threads = 256;
    const auto blocks = static_cast<unsigned>(std::min<std::size_t>(65535, 1 + (count - 1) / threads));
    reduce_kernel<<<blocks, threads>>>(static_cast<const float*>(buffers.input),
        static_cast<float*>(buffers.output), count, width, inner, op);
    if (report(cudaGetLastError(), "CUDA kernel launch") ||
        report(cudaDeviceSynchronize(), "CUDA kernel execution") ||
        report(cudaMemcpy(output, buffers.output, output_bytes, cudaMemcpyDeviceToHost), "cudaMemcpy(output)"))
        return 1;
    return 0;
}
