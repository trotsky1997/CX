#include <cuda_runtime.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <limits>

namespace {

__global__ void rope_kernel(const float* input, float* output,
                            std::size_t count, std::size_t sequence,
                            std::size_t features, std::size_t rotary_dimension,
                            std::size_t position_offset, double theta) {
    const std::size_t stride = std::size_t(gridDim.x) * blockDim.x;
    for (std::size_t i = std::size_t(blockIdx.x) * blockDim.x + threadIdx.x;
         i < count; i += stride) {
        const std::size_t feature = i % features;
        if (feature >= rotary_dimension) {
            output[i] = input[i];
            continue;
        }
        const std::size_t pair = feature / 2;
        const std::size_t first = i - feature + 2 * pair;
        const std::size_t position = position_offset + (i / features) % sequence;
        const double frequency = pow(theta, -2.0 * double(pair) / double(rotary_dimension));
        const double angle = double(position) * frequency;
        double sine, cosine;
        sincos(angle, &sine, &cosine);
        const double x = input[first];
        const double y = input[first + 1];
        output[i] = static_cast<float>((feature & 1) ? x * sine + y * cosine
                                                     : x * cosine - y * sine);
    }
}

struct Resources {
    int previous = -1;
    bool switched = false;
    cudaStream_t stream = nullptr;
    void* input = nullptr;
    void* output = nullptr;

    ~Resources() {
        // Drain outstanding copies and launches on every error path before
        // releasing device memory or returning host storage to the caller.
        if (stream) cudaStreamSynchronize(stream);
        if (output) cudaFree(output);
        if (input) cudaFree(input);
        if (stream) cudaStreamDestroy(stream);
        if (switched) cudaSetDevice(previous);
    }
};

} // namespace

extern "C" int cx_tensor_cuda_rope_raw(const void* input, void* output,
        std::size_t count, std::size_t sequence, std::size_t features,
        std::size_t rotary_dimension, std::size_t position_offset, double theta,
        int device, char* message, std::size_t capacity) {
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
    if (rotary_dimension % 2 || rotary_dimension > features ||
        !std::isfinite(theta) || theta <= 0.0)
        return fail("invalid CUDA RoPE options");
    if (sequence && position_offset > std::numeric_limits<std::size_t>::max() - (sequence - 1))
        return fail("CUDA RoPE position overflow");
    if (count > std::numeric_limits<std::size_t>::max() / sizeof(float))
        return fail("CUDA RoPE size overflow");
    if (count && (!sequence || !features || count % features ||
                  (count / features) % sequence || !input || !output))
        return fail("invalid CUDA RoPE storage or dimensions");
    int devices = 0;
    if (check(cudaGetDeviceCount(&devices), "cudaGetDeviceCount")) return 1;
    if (device < 0 || device >= devices) return fail("invalid CUDA device or no CUDA device available");
    Resources resources;
    if (check(cudaGetDevice(&resources.previous), "cudaGetDevice")) return 1;
    if (device != resources.previous) {
        if (check(cudaSetDevice(device), "cudaSetDevice")) return 1;
        resources.switched = true;
    }
    if (count) {
        const std::size_t bytes = count * sizeof(float);
        if (check(cudaStreamCreateWithFlags(&resources.stream, cudaStreamNonBlocking), "cudaStreamCreateWithFlags") ||
            check(cudaMalloc(&resources.input, bytes), "cudaMalloc(input)") ||
            check(cudaMalloc(&resources.output, bytes), "cudaMalloc(output)") ||
            check(cudaMemcpyAsync(resources.input, input, bytes, cudaMemcpyHostToDevice, resources.stream), "cudaMemcpyAsync(upload)"))
            return 1;
        constexpr unsigned threads = 256;
        const unsigned blocks = static_cast<unsigned>(
            std::min<std::size_t>(65535, 1 + (count - 1) / threads));
        rope_kernel<<<blocks, threads, 0, resources.stream>>>(
            static_cast<const float*>(resources.input), static_cast<float*>(resources.output),
            count, sequence, features, rotary_dimension, position_offset, theta);
        if (check(cudaGetLastError(), "CUDA RoPE kernel launch") ||
            check(cudaMemcpyAsync(output, resources.output, bytes, cudaMemcpyDeviceToHost, resources.stream), "cudaMemcpyAsync(download)") ||
            check(cudaStreamSynchronize(resources.stream), "CUDA RoPE stream execution"))
            return 1;
    }
    // Report cleanup errors on the successful path. The destructor handles
    // any remaining resources if an operation fails.
    if (resources.output) {
        void* p = resources.output;
        resources.output = nullptr;
        if (check(cudaFree(p), "cudaFree(output)")) return 1;
    }
    if (resources.input) {
        void* p = resources.input;
        resources.input = nullptr;
        if (check(cudaFree(p), "cudaFree(input)")) return 1;
    }
    if (resources.stream) {
        cudaStream_t stream = resources.stream;
        resources.stream = nullptr;
        if (check(cudaStreamDestroy(stream), "cudaStreamDestroy")) return 1;
    }
    if (resources.switched) {
        if (check(cudaSetDevice(resources.previous), "cudaSetDevice(restore)")) return 1;
        resources.switched = false;
    }
    return 0;
}
