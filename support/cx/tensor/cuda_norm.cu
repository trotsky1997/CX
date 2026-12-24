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
    void* output = nullptr;
    DeviceBuffers() = default;
    DeviceBuffers(const DeviceBuffers&) = delete;
    DeviceBuffers& operator=(const DeviceBuffers&) = delete;
    ~DeviceBuffers() {
        if (output) cudaFree(output);
        if (input) cudaFree(input);
    }
};

// One CUDA thread owns each logical row. A row may be strided when the
// normalization axis is not the last dimension of the packed tensor.
__global__ void norm_kernel(const float* input, float* output,
                            std::size_t rows, std::size_t width,
                            std::size_t inner, float epsilon, bool centered) {
    const auto stride = std::size_t(gridDim.x) * blockDim.x;
    for (auto row = std::size_t(blockIdx.x) * blockDim.x + threadIdx.x;
         row < rows; row += stride) {
        const auto base = (row / inner) * width * inner + row % inner;
        double mean = 0.0;
        double m2 = 0.0;
        double squares = 0.0;
        for (std::size_t k = 0; k < width; ++k) {
            const double x = input[base + k * inner];
            if (centered) {
                const double delta = x - mean;
                mean += delta / static_cast<double>(k + 1);
                m2 += delta * (x - mean);
            } else {
                squares += x * x;
            }
        }
        const double variance = (centered ? m2 : squares) / static_cast<double>(width);
        const double denominator = sqrt(variance + static_cast<double>(epsilon));
        for (std::size_t k = 0; k < width; ++k) {
            const auto index = base + k * inner;
            output[index] = static_cast<float>((static_cast<double>(input[index]) - mean) / denominator);
        }
    }
}
} // namespace

extern "C" int cx_tensor_cuda_norm_raw(const void* input, void* output,
        std::size_t rows, std::size_t width, std::size_t inner,
        float epsilon, bool centered, char* message, std::size_t capacity) {
    auto fail = [&](const char* text) {
        if (capacity) std::snprintf(message, capacity, "%s", text);
        return 1;
    };
    auto report = [&](cudaError_t status, const char* operation) {
        if (status == cudaSuccess) return false;
        if (capacity) std::snprintf(message, capacity, "%s: %s", operation, cudaGetErrorString(status));
        return true;
    };
    if (!std::isfinite(epsilon) || epsilon < 0) return fail("Invalid CUDA normalization epsilon");
    if (!rows) return 0;
    if (!width || !inner || rows % inner || !input || !output)
        return fail("Invalid CUDA normalization arguments");
    constexpr auto limit = std::numeric_limits<std::size_t>::max() / sizeof(float);
    if (rows > limit / width) return fail("CUDA normalization byte size overflow");
    const auto bytes = rows * width * sizeof(float);
    int devices = 0;
    if (report(cudaGetDeviceCount(&devices), "cudaGetDeviceCount")) return 1;
    if (!devices) return fail("no CUDA device available");

    DeviceBuffers buffers;
    if (report(cudaMalloc(&buffers.input, bytes), "cudaMalloc(input)") ||
        report(cudaMemcpy(buffers.input, input, bytes, cudaMemcpyHostToDevice), "cudaMemcpy(input)") ||
        report(cudaMalloc(&buffers.output, bytes), "cudaMalloc(output)")) return 1;

    constexpr unsigned threads = 256;
    const auto blocks = static_cast<unsigned>(std::min<std::size_t>(65535, 1 + (rows - 1) / threads));
    norm_kernel<<<blocks, threads>>>(static_cast<const float*>(buffers.input),
        static_cast<float*>(buffers.output), rows, width, inner, epsilon, centered);
    if (report(cudaGetLastError(), "CUDA kernel launch") ||
        report(cudaDeviceSynchronize(), "CUDA kernel execution") ||
        report(cudaMemcpy(output, buffers.output, bytes, cudaMemcpyDeviceToHost), "cudaMemcpy(output)")) return 1;
    return 0;
}
