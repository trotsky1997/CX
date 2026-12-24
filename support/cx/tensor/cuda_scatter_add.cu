// SPDX-License-Identifier: Apache-2.0
#include "cuda_scatter_add.hpp"
#include <cuda_runtime.h>

#include <algorithm>
#include <cstdio>
#include <limits>
#include <new>
#include <stdexcept>
#include <vector>

namespace cx::tensor {
namespace {

int fail(char* message, std::size_t capacity, const char* text) {
    if (message && capacity) std::snprintf(message, capacity, "%s", text);
    return 1;
}

int report(cudaError_t status, const char* operation, char* message,
           std::size_t capacity) {
    if (status == cudaSuccess) return 0;
    if (message && capacity)
        std::snprintf(message, capacity, "%s: %s", operation,
                      cudaGetErrorString(status));
    return 1;
}

struct Allocation {
    void* ptr = nullptr;
    Allocation() = default;
    Allocation(const Allocation&) = delete;
    Allocation& operator=(const Allocation&) = delete;
    ~Allocation() { if (ptr) cudaFree(ptr); }
};

bool shape_count(const std::size_t* shape, std::size_t rank,
                 std::size_t& count) {
    count = 1;
    for (std::size_t i = 0; i < rank; ++i) {
        if (shape[i] && count > std::numeric_limits<std::size_t>::max() / shape[i])
            return false;
        count *= shape[i];
    }
    return true;
}

// Build and validate all destinations before modifying output.
int destinations(std::size_t base_count, std::size_t update_count,
                 const std::int64_t* indices, std::size_t index_count,
                 const std::size_t* bs, const std::size_t* us,
                 std::size_t rank, std::size_t axis, bool full,
                 std::size_t output_count, std::vector<std::size_t>& dst,
                 char* message, std::size_t capacity) {
    const auto bad = [&](const char* s) { return fail(message, capacity, s); };
    if (rank && (!bs || !us)) return bad("null shape");
    if (index_count && !indices) return bad("null indices");
    std::size_t nb, nu;
    if (!shape_count(bs, rank, nb) || !shape_count(us, rank, nu))
        return bad("shape size overflow");
    const auto limit = std::numeric_limits<std::size_t>::max();
    if (nb > limit / sizeof(float) || nu > limit / sizeof(float) ||
        nu > limit / sizeof(std::size_t)) return bad("byte size overflow");
    if (nb != base_count || nu != update_count || nb != output_count)
        return bad("storage count does not match shape");
    if (full) {
        for (std::size_t d = 0; d < rank; ++d)
            if (bs[d] != us[d]) return bad("full-index shapes must match");
        if (index_count != nu) return bad("full-index count mismatch");
    } else {
        if (axis >= rank) return bad("axis out of range");
        for (std::size_t d = 0; d < rank; ++d)
            if (d != axis && bs[d] != us[d]) return bad("axis shape mismatch");
        if (index_count != us[axis]) return bad("axis index count mismatch");
    }
    try {
        dst.resize(nu);
    } catch (const std::bad_alloc&) {
        return bad("destination allocation failed");
    } catch (const std::length_error&) {
        return bad("destination count too large");
    }
    if (full) {
        for (std::size_t i = 0; i < nu; ++i) {
            if (indices[i] < 0 || static_cast<std::uint64_t>(indices[i]) >= nb)
                return bad("index out of range");
            dst[i] = static_cast<std::size_t>(indices[i]);
        }
    } else if (nu) {
        std::size_t inner = 1;
        for (std::size_t d = axis + 1; d < rank; ++d) inner *= us[d];
        const auto width = us[axis];
        for (std::size_t i = 0; i < index_count; ++i)
            if (indices[i] < 0 || static_cast<std::uint64_t>(indices[i]) >= bs[axis])
                return bad("axis index out of range");
        for (std::size_t i = 0; i < nu; ++i) {
            const auto position = (i / inner) % width;
            const auto outer = (i / inner) / width;
            dst[i] = (outer * bs[axis] + static_cast<std::size_t>(indices[position]))
                     * inner + i % inner;
        }
    }
    return 0;
}

__global__ void clear_touched(float* output, const std::size_t* dst,
                              std::size_t count) {
    const auto stride = std::size_t(gridDim.x) * blockDim.x;
    for (auto i = std::size_t(blockIdx.x) * blockDim.x + threadIdx.x;
         i < count; i += stride)
        atomicExch(output + dst[i], 0.0f);
}

__global__ void scatter_add(const float* updates, float* output,
                            const std::size_t* dst, std::size_t count) {
    const auto stride = std::size_t(gridDim.x) * blockDim.x;
    for (auto i = std::size_t(blockIdx.x) * blockDim.x + threadIdx.x;
         i < count; i += stride)
        atomicAdd(output + dst[i], updates[i]);
}

int execute(const float* base, const float* updates, float* output,
            std::size_t nb, const std::vector<std::size_t>& dst,
            bool include_base, char* message, std::size_t capacity) {
    if ((nb && (!base || !output)) || (!dst.empty() && !updates))
        return fail(message, capacity, "null F32 pointer");
    Allocation mapping;
    const auto report_error = [&](cudaError_t s, const char* op) {
        return report(s, op, message, capacity);
    };
    if (!dst.empty() &&
        (report_error(cudaMalloc(&mapping.ptr, dst.size() * sizeof(std::size_t)), "cudaMalloc(indices)") ||
         report_error(cudaMemcpy(mapping.ptr, dst.data(), dst.size() * sizeof(std::size_t),
                                 cudaMemcpyHostToDevice), "cudaMemcpy(indices)"))) return 1;
    if (nb && base != output &&
        report_error(cudaMemcpy(output, base, nb * sizeof(float), cudaMemcpyDeviceToDevice),
                     "cudaMemcpy(base)")) return 1;
    if (!dst.empty()) {
        constexpr unsigned threads = 256;
        const auto blocks = static_cast<unsigned>(std::min<std::size_t>(
            65535, 1 + (dst.size() - 1) / threads));
        const auto* map = static_cast<const std::size_t*>(mapping.ptr);
        if (!include_base) {
            clear_touched<<<blocks, threads>>>(output, map, dst.size());
            if (report_error(cudaGetLastError(), "clear_touched launch")) return 1;
        }
        scatter_add<<<blocks, threads>>>(updates, output, map, dst.size());
        if (report_error(cudaGetLastError(), "scatter_add launch")) return 1;
    }
    return report_error(cudaDeviceSynchronize(), "scatter_add execution");
}

} // namespace

int cuda_scatter_add_device_f32(const float* base, std::size_t nb,
                                const float* updates, std::size_t nu,
                                const std::int64_t* indices, std::size_t ni,
                                const std::size_t* bs, const std::size_t* us,
                                std::size_t rank, std::size_t axis, bool full,
                                bool include_base, float* output, std::size_t no,
                                char* message, std::size_t capacity) {
    std::vector<std::size_t> dst;
    if (destinations(nb, nu, indices, ni, bs, us, rank, axis, full, no, dst,
                     message, capacity)) return 1;
    return execute(base, updates, output, nb, dst, include_base, message, capacity);
}

int cuda_scatter_add_f32(const float* base, std::size_t nb,
                         const float* updates, std::size_t nu,
                         const std::int64_t* indices, std::size_t ni,
                         const std::size_t* bs, const std::size_t* us,
                         std::size_t rank, std::size_t axis, bool full,
                         bool include_base, float* output, std::size_t no,
                         char* message, std::size_t capacity) {
    std::vector<std::size_t> dst;
    if (destinations(nb, nu, indices, ni, bs, us, rank, axis, full, no, dst,
                     message, capacity)) return 1;
    if ((nb && (!base || !output)) || (nu && !updates))
        return fail(message, capacity, "null F32 pointer");
    if (!nb && !nu) return 0;
    Allocation b, u, o;
    const auto check = [&](cudaError_t s, const char* op) {
        return report(s, op, message, capacity);
    };
    int devices = 0;
    if (check(cudaGetDeviceCount(&devices), "cudaGetDeviceCount")) return 1;
    if (!devices) return fail(message, capacity, "no CUDA device available");
    if (nb && (check(cudaMalloc(&b.ptr, nb * sizeof(float)), "cudaMalloc(base)") ||
               check(cudaMalloc(&o.ptr, nb * sizeof(float)), "cudaMalloc(output)") ||
               check(cudaMemcpy(b.ptr, base, nb * sizeof(float), cudaMemcpyHostToDevice),
                     "cudaMemcpy(base)"))) return 1;
    if (nu && (check(cudaMalloc(&u.ptr, nu * sizeof(float)), "cudaMalloc(updates)") ||
               check(cudaMemcpy(u.ptr, updates, nu * sizeof(float), cudaMemcpyHostToDevice),
                     "cudaMemcpy(updates)"))) return 1;
    if (execute(static_cast<const float*>(b.ptr), static_cast<const float*>(u.ptr),
                static_cast<float*>(o.ptr), nb, dst, include_base, message, capacity)) return 1;
    if (nb && check(cudaMemcpy(output, o.ptr, nb * sizeof(float), cudaMemcpyDeviceToHost),
                    "cudaMemcpy(output)")) return 1;
    return 0;
}

} // namespace cx::tensor
