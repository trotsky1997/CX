#include <cuda_runtime.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <limits>

namespace {

__device__ float stable_sigmoid(float x) {
    const float e = expf(-fabsf(x));
    return x >= 0.0f ? 1.0f / (1.0f + e) : e / (1.0f + e);
}

__device__ float activation(float x, int op) {
    if (isnan(x)) return x;
    switch (op) {
    case 0: return x > 0.0f ? x : 0.0f;
    case 1: return stable_sigmoid(x);
    case 2: return tanhf(x);
    case 3:
        if (isinf(x)) return x > 0.0f ? x : -0.0f;
        return x * stable_sigmoid(x);
    case 4:
        if (isinf(x)) return x > 0.0f ? x : -0.0f;
        // erfc avoids cancellation in the negative tail.
        return x * (0.5f * erfcf(-x * 0.7071067811865475f));
    default: return x;
    }
}

__global__ void activation_kernel(const float* input, float* output,
                                  std::size_t count, int op) {
    const std::size_t stride = std::size_t(gridDim.x) * blockDim.x;
    for (std::size_t i = std::size_t(blockIdx.x) * blockDim.x + threadIdx.x;
         i < count; i += stride)
        output[i] = activation(input[i], op);
}

struct Resources {
    int previous = -1;
    bool switched = false;
    void* input = nullptr;
    void* output = nullptr;
    ~Resources() {
        if (output) cudaFree(output);
        if (input) cudaFree(input);
        if (switched) cudaSetDevice(previous);
    }
};

} // namespace

extern "C" int cx_tensor_cuda_activation_raw(const void* input, void* output,
        std::size_t count, int op, int device, char* message, std::size_t capacity) {
    auto fail = [&](const char* reason) {
        if (message && capacity) std::snprintf(message, capacity, "%s", reason);
        return 1;
    };
    auto check = [&](cudaError_t status, const char* name) {
        if (status == cudaSuccess) return false;
        if (message && capacity)
            std::snprintf(message, capacity, "%s: %s", name, cudaGetErrorString(status));
        return true;
    };
    if (op < 0 || op > 4) return fail("unknown CUDA activation");
    if (count > std::numeric_limits<std::size_t>::max() / sizeof(float))
        return fail("CUDA activation size overflow");
    int devices = 0;
    if (check(cudaGetDeviceCount(&devices), "cudaGetDeviceCount")) return 1;
    if (!devices) return fail("no CUDA device available");
    if (device < 0 || device >= devices) return fail("invalid CUDA device");
    Resources resources;
    if (check(cudaGetDevice(&resources.previous), "cudaGetDevice")) return 1;
    if (device != resources.previous) {
        if (check(cudaSetDevice(device), "cudaSetDevice")) return 1;
        resources.switched = true;
    }
    if (!count) return 0;
    const std::size_t bytes = count * sizeof(float);
    if (check(cudaMalloc(&resources.input, bytes), "cudaMalloc(input)") ||
        check(cudaMalloc(&resources.output, bytes), "cudaMalloc(output)") ||
        check(cudaMemcpy(resources.input, input, bytes, cudaMemcpyHostToDevice), "cudaMemcpy(upload)"))
        return 1;
    constexpr unsigned threads = 256;
    const unsigned blocks = static_cast<unsigned>(
        std::min<std::size_t>(65535, 1 + (count - 1) / threads));
    activation_kernel<<<blocks, threads>>>(static_cast<const float*>(resources.input),
        static_cast<float*>(resources.output), count, op);
    if (check(cudaGetLastError(), "CUDA kernel launch") ||
        check(cudaDeviceSynchronize(), "CUDA kernel execution") ||
        check(cudaMemcpy(output, resources.output, bytes, cudaMemcpyDeviceToHost), "cudaMemcpy(download)"))
        return 1;
    return 0;
}
