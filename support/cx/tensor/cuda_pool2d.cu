
#include <cuda_runtime.h>
#include <cstddef>
#include <math_constants.h>

namespace {

struct PoolGeometry {
    std::size_t channels, height, width, out_height, out_width;
    std::size_t kernel_h, kernel_w, stride_h, stride_w, top, left;
    bool include_pad;
};

template<bool Average>
__global__ void pool2d_kernel(const float* input, float* output,
                              std::size_t count, PoolGeometry g) {
    const std::size_t step = std::size_t(blockDim.x) * gridDim.x;
    for (std::size_t index = std::size_t(blockIdx.x) * blockDim.x + threadIdx.x;
         index < count; index += step) {
        const std::size_t ox = index % g.out_width;
        const std::size_t oy = (index / g.out_width) % g.out_height;
        const std::size_t plane = (index / g.out_width) / g.out_height;
        const std::size_t y0 = oy * g.stride_h;
        const std::size_t x0 = ox * g.stride_w;
        const std::size_t base = plane * g.height * g.width;
        float value = Average ? 0.0f : -CUDART_INF_F;
        std::size_t valid = 0;
        bool has_nan = false;
        for (std::size_t ky = 0; ky < g.kernel_h; ++ky) {
            const std::size_t py = y0 + ky;
            if (py < g.top || py - g.top >= g.height) continue;
            const std::size_t iy = py - g.top;
            for (std::size_t kx = 0; kx < g.kernel_w; ++kx) {
                const std::size_t px = x0 + kx;
                if (px < g.left || px - g.left >= g.width) continue;
                const float sample = input[base + iy * g.width + (px - g.left)];
                ++valid;
                if constexpr (Average) {
                    value += sample;
                } else {
                    if (isnan(sample)) has_nan = true;
                    else if (sample > value) value = sample;
                }
            }
        }
        if constexpr (Average) {
            const double divisor = g.include_pad
                ? double(g.kernel_h) * double(g.kernel_w) : double(valid);
            output[index] = float(double(value) / divisor);
        } else {
            output[index] = has_nan ? CUDART_NAN_F : value;
        }
    }
}

} // namespace

cudaError_t cx_cuda_pool2d_launch(const float* input, float* output,
                                 std::size_t n, std::size_t c,
                                 std::size_t h, std::size_t w,
                                 std::size_t oh, std::size_t ow,
                                 std::size_t kernel_h, std::size_t kernel_w,
                                 std::size_t stride_h, std::size_t stride_w,
                                 std::size_t padding_top, std::size_t padding_left,
                                 bool include_pad,bool average,
                                 cudaStream_t stream) {
    // The caller has checked the element counts and buffer size limits.
    const std::size_t count = n * c * oh * ow;
    if (!count) return cudaSuccess;
    const PoolGeometry geometry{c,h,w,oh,ow,kernel_h,kernel_w,stride_h,stride_w,padding_top,padding_left,include_pad};
    constexpr unsigned threads = 256;
    const std::size_t needed = 1 + (count - 1) / threads;
    const unsigned blocks = static_cast<unsigned>(needed < 65535 ? needed : 65535);
    if (!average)
        pool2d_kernel<false><<<blocks, threads, 0, stream>>>(input, output, count, geometry);
    else
        pool2d_kernel<true><<<blocks, threads, 0, stream>>>(input, output, count, geometry);
    return cudaGetLastError();
}
