// SPDX-License-Identifier: Apache-2.0
#include <cuda_runtime.h>

#include <algorithm>
#include <cstddef>
#include <cstdio>

namespace {
struct DeviceResources {
    void* input = nullptr;
    void* output = nullptr;
    cudaStream_t stream = nullptr;
    ~DeviceResources() {
        if (stream) {
            cudaStreamSynchronize(stream);
            cudaStreamDestroy(stream);
        }
        if (output) cudaFree(output);
        if (input) cudaFree(input);
    }
};

__device__ double source_coordinate(std::size_t out_index, std::size_t in_size,
                                    std::size_t out_size, bool align_corners) {
    if (align_corners) {
        if (out_size <= 1) return 0.0;
        return static_cast<double>(out_index) * static_cast<double>(in_size - 1) /
               static_cast<double>(out_size - 1);
    }
    double coordinate = (static_cast<double>(out_index) + 0.5) *
                        static_cast<double>(in_size) / static_cast<double>(out_size) - 0.5;
    if (coordinate < 0.0) coordinate = 0.0;
    const double maximum = static_cast<double>(in_size - 1);
    if (coordinate > maximum) coordinate = maximum;
    return coordinate;
}

__global__ void resize_kernel(const float* input, float* output,
                              std::size_t batches, std::size_t channels,
                              std::size_t input_h, std::size_t input_w,
                              std::size_t output_h, std::size_t output_w,
                              bool align_corners, bool bilinear,
                              std::size_t total) {
    const std::size_t stride = static_cast<std::size_t>(gridDim.x) * blockDim.x;
    for (std::size_t index = static_cast<std::size_t>(blockIdx.x) * blockDim.x + threadIdx.x;
         index < total; index += stride) {
        const std::size_t ow = index % output_w;
        const std::size_t oh = (index / output_w) % output_h;
        const std::size_t channel = (index / (output_w * output_h)) % channels;
        const std::size_t batch = index / (output_w * output_h * channels);
        const std::size_t input_plane = input_h * input_w;
        const std::size_t input_offset = (batch * channels + channel) * input_plane;
        const double sy = source_coordinate(oh, input_h, output_h, align_corners);
        const double sx = source_coordinate(ow, input_w, output_w, align_corners);
        if (!bilinear) {
            const std::size_t iy = min(static_cast<std::size_t>(sy + 0.5), input_h - 1);
            const std::size_t ix = min(static_cast<std::size_t>(sx + 0.5), input_w - 1);
            output[index] = input[input_offset + iy * input_w + ix];
            continue;
        }
        const std::size_t y0 = static_cast<std::size_t>(sy);
        const std::size_t x0 = static_cast<std::size_t>(sx);
        const std::size_t y1 = min(y0 + 1, input_h - 1);
        const std::size_t x1 = min(x0 + 1, input_w - 1);
        const double fy = sy - static_cast<double>(y0);
        const double fx = sx - static_cast<double>(x0);
        const double top = static_cast<double>(input[input_offset + y0 * input_w + x0]) * (1.0 - fx) +
                           static_cast<double>(input[input_offset + y0 * input_w + x1]) * fx;
        const double bottom = static_cast<double>(input[input_offset + y1 * input_w + x0]) * (1.0 - fx) +
                              static_cast<double>(input[input_offset + y1 * input_w + x1]) * fx;
        output[index] = static_cast<float>(top * (1.0 - fy) + bottom * fy);
    }
}
} // namespace

extern "C" int cx_tensor_cuda_resize2d_raw(
    const void* input, void* output,
    std::size_t batches, std::size_t channels,
    std::size_t input_h, std::size_t input_w,
    std::size_t output_h, std::size_t output_w,
    bool align_corners, bool bilinear,
    char* message, std::size_t capacity) {
    auto fail = [&](cudaError_t status, const char* operation) {
        if (status == cudaSuccess) return false;
        if (capacity) std::snprintf(message, capacity, "%s: %s", operation, cudaGetErrorString(status));
        return true;
    };
    int devices = 0;
    if (fail(cudaGetDeviceCount(&devices), "cudaGetDeviceCount")) return 1;
    if (!devices) {
        if (capacity) std::snprintf(message, capacity, "no CUDA device available");
        return 1;
    }
    if (!batches || !channels || !input_h || !input_w || !output_h || !output_w) {
        if (capacity) std::snprintf(message, capacity, "resize2d dimensions must be positive");
        return 1;
    }
    const std::size_t input_count = batches * channels * input_h * input_w;
    const std::size_t output_count = batches * channels * output_h * output_w;
    if (input_count > static_cast<std::size_t>(-1) / sizeof(float) ||
        output_count > static_cast<std::size_t>(-1) / sizeof(float)) {
        if (capacity) std::snprintf(message, capacity, "resize2d byte count overflow");
        return 1;
    }
    DeviceResources resources;
    if (fail(cudaStreamCreate(&resources.stream), "cudaStreamCreate") ||
        fail(cudaMalloc(&resources.input, input_count * sizeof(float)), "cudaMalloc(input)") ||
        fail(cudaMalloc(&resources.output, output_count * sizeof(float)), "cudaMalloc(output)") ||
        fail(cudaMemcpyAsync(resources.input, input, input_count * sizeof(float),
                             cudaMemcpyHostToDevice, resources.stream), "cudaMemcpyAsync(input)"))
        return 1;
    constexpr unsigned threads = 256;
    const unsigned blocks = static_cast<unsigned>(std::min<std::size_t>(65535,
        1 + (output_count - 1) / threads));
    resize_kernel<<<blocks, threads, 0, resources.stream>>>(
        static_cast<const float*>(resources.input), static_cast<float*>(resources.output),
        batches, channels, input_h, input_w, output_h, output_w,
        align_corners, bilinear, output_count);
    if (fail(cudaGetLastError(), "CUDA resize2d kernel launch") ||
        fail(cudaMemcpyAsync(output, resources.output, output_count * sizeof(float),
                             cudaMemcpyDeviceToHost, resources.stream), "cudaMemcpyAsync(output)") ||
        fail(cudaStreamSynchronize(resources.stream), "cudaStreamSynchronize"))
        return 1;
    return 0;
}
