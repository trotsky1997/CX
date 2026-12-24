// SPDX-License-Identifier: Apache-2.0
// Source-only tests. Link with cuda_scatter_add.cu and the CUDA runtime.
#include <cx/tensor/cuda_scatter_add.hpp>
#include <cuda_runtime_api.h>

#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

using cx::tensor::cuda_scatter_add_f32;
using cx::tensor::cuda_scatter_add_device_f32;

namespace {
void axis_duplicates() {
    const std::size_t bs[] = {2, 3}, us[] = {2, 4};
    const std::int64_t indices[] = {2, 0, 2, 2};
    const float base[] = {1, 2, 3, 4, 5, 6};
    const float updates[] = {1, 2, 3, 4, 5, 6, 7, 8};
    const float expected[] = {3, 2, 11, 10, 5, 26};
    const float without_base[] = {2, 2, 8, 6, 5, 20};
    float output[6] = {};
    char message[256] = {};
    int status = cuda_scatter_add_f32(base, 6, updates, 8, indices, 4, bs, us, 2,
                                      1, false, true, output, 6, message, sizeof(message));
    assert(status == 0);
    for (std::size_t i = 0; i < 6; ++i) assert(output[i] == expected[i]);
    status = cuda_scatter_add_f32(base, 6, updates, 8, indices, 4, bs, us, 2,
                                 1, false, false, output, 6, message, sizeof(message));
    assert(status == 0);
    for (std::size_t i = 0; i < 6; ++i) assert(output[i] == without_base[i]);
}

void full_indices() {
    const std::size_t shape[] = {2, 2};
    const std::int64_t indices[] = {3, 3, 0, 3};
    const float base[] = {10, 20, 30, 40}, updates[] = {1, 2, 3, 4};
    float output[4] = {};
    const float expected[] = {13, 20, 30, 47};
    char message[256] = {};
    int status = cuda_scatter_add_f32(base, 4, updates, 4, indices, 4, shape, shape,
                                      2, 0, true, true, output, 4, message, sizeof(message));
    assert(status == 0);
    for (std::size_t i = 0; i < 4; ++i) assert(output[i] == expected[i]);
}

void invalid_inputs() {
    const std::size_t bs[] = {2, 3}, us[] = {2, 2}, bad_shape[] = {3, 2};
    const std::int64_t bad[] = {0, 3}, negative[] = {-1, 1};
    const float base[6] = {}, updates[4] = {};
    float output[6] = {9, 9, 9, 9, 9, 9};
    char message[256] = {};
    auto run = [&](const std::int64_t* idx, const std::size_t* shape,
                   std::size_t axis, std::size_t count) {
        return cuda_scatter_add_f32(base, 6, updates, 4, idx, count, bs, shape, 2,
                                     axis, false, true, output, 6, message, sizeof(message));
    };
    assert(run(bad, us, 1, 2) != 0);
    assert(message[0] != '\0');
    assert(run(negative, us, 1, 2) != 0);
    assert(run(bad, us, 2, 2) != 0);
    assert(run(bad, bad_shape, 1, 2) != 0);
    assert(run(bad, us, 1, 1) != 0);
    for (float value : output) assert(value == 9);
}

void empty_updates() {
    const std::size_t bs[] = {2, 3}, us[] = {2, 0};
    const float base[] = {1, 2, 3, 4, 5, 6};
    float output[6] = {};
    char message[256] = {};
    const int status = cuda_scatter_add_f32(base, 6, nullptr, 0, nullptr, 0,
        bs, us, 2, 1, false, false, output, 6, message, sizeof(message));
    assert(status == 0);
    for (std::size_t i = 0; i < 6; ++i) assert(output[i] == base[i]);
}

void device_in_place() {
    const std::size_t shape[] = {3};
    const std::int64_t indices[] = {1, 1, 2};
    const float base[] = {1, 2, 3}, updates[] = {4, 5, 6};
    float* db = nullptr;
    float* du = nullptr;
    assert(cudaMalloc(reinterpret_cast<void**>(&db), sizeof(base)) == cudaSuccess);
    assert(cudaMalloc(reinterpret_cast<void**>(&du), sizeof(updates)) == cudaSuccess);
    assert(cudaMemcpy(db, base, sizeof(base), cudaMemcpyHostToDevice) == cudaSuccess);
    assert(cudaMemcpy(du, updates, sizeof(updates), cudaMemcpyHostToDevice) == cudaSuccess);
    char message[256] = {};
    const int status = cuda_scatter_add_device_f32(db, 3, du, 3, indices, 3,
        shape, shape, 1, 0, false, false, db, 3, message, sizeof(message));
    assert(status == 0);
    float output[3] = {};
    assert(cudaMemcpy(output, db, sizeof(output), cudaMemcpyDeviceToHost) == cudaSuccess);
    assert(output[0] == 1 && output[1] == 9 && output[2] == 6);
    assert(cudaFree(du) == cudaSuccess);
    assert(cudaFree(db) == cudaSuccess);
}
} // namespace

int main() {
    invalid_inputs();
    int devices = 0;
    if (cudaGetDeviceCount(&devices) != cudaSuccess || devices == 0) return 0;
    axis_duplicates();
    full_indices();
    empty_updates();
    device_in_place();
}
