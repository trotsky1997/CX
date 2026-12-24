#include <cstddef>
#include <cstdint>
#include <cuda_runtime.h>

namespace {

__global__ void gather_rows_kernel(const float* table, const std::int64_t* indices,
                                   float* output, std::size_t index_count,
                                   std::size_t width) {
    const std::size_t count = index_count * width;
    const std::size_t first = static_cast<std::size_t>(blockIdx.x) * blockDim.x + threadIdx.x;
    const std::size_t stride = static_cast<std::size_t>(blockDim.x) * gridDim.x;
    for (std::size_t element = first; element < count; element += stride) {
        const std::size_t output_row = element / width;
        const std::size_t column = element % width;
        const std::size_t input_row = static_cast<std::size_t>(indices[output_row]);
        output[element] = table[input_row * width + column];
    }
}

} // namespace

extern "C" cudaError_t cx_cuda_embedding_gather(
    const float* table, const std::int64_t* indices, float* output,
    std::size_t index_count, std::size_t width, cudaStream_t stream) {
    if (index_count == 0 || width == 0) return cudaSuccess;
    const std::size_t elements = index_count * width;
    constexpr unsigned int threads = 256;
    const std::size_t needed = (elements + threads - 1) / threads;
    const unsigned int blocks = static_cast<unsigned int>(needed > 65535 ? 65535 : needed);
    gather_rows_kernel<<<blocks, threads, 0, stream>>>(table, indices, output, index_count, width);
    return cudaGetLastError();
}
