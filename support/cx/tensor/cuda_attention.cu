// SPDX-License-Identifier: Apache-2.0
#include "cuda_attention.hpp"
#include <cuda_runtime.h>
#include <math_constants.h>
#include <cstdio>

namespace cx::tensor {
namespace {
__device__ bool score(const float* q, const float* k, const float* mask,
    CudaAttentionShape s, std::size_t b, std::size_t row, std::size_t j,
    double& value) {
    if (s.causal && j > s.causal_offset + row) return false;
    const float bias = mask ? mask[b * s.mask_batch_stride +
        row * s.mask_query_stride + j * s.mask_key_stride] : 0.0f;
    if (bias == -CUDART_INF_F) return false;
    double dot = 0;
    for (std::size_t f = 0; f < s.features; ++f)
        dot += double(q[(b*s.queries + row)*s.features + f]) *
               double(k[(b*s.keys + j)*s.features + f]);
    value = dot / sqrt(double(s.features)) + double(bias);
    return true;
}
__global__ void attention(const float* q, const float* k, const float* v,
    const float* mask, float* out, CudaAttentionShape s, std::size_t count) {
    for (auto i = std::size_t(blockIdx.x) * blockDim.x + threadIdx.x;
         i < count; i += std::size_t(gridDim.x) * blockDim.x) {
        const auto feature = i % s.outputs;
        const auto row = (i / s.outputs) % s.queries;
        const auto batch = (i / s.outputs) / s.queries;
        double maximum = -CUDART_INF, x;
        std::size_t allowed = 0, positive = 0;
        bool nan = false;
        for (std::size_t j = 0; j < s.keys; ++j) {
            if (!score(q,k,mask,s,batch,row,j,x)) continue;
            ++allowed;
            nan = nan || isnan(x);
            positive += x == CUDART_INF;
            if (x > maximum) maximum = x;
        }
        if (nan) { out[i] = CUDART_NAN_F; continue; }
        if (!allowed) { out[i] = 0; continue; }
        double denominator = 0;
        if (!positive && maximum != -CUDART_INF)
            for (std::size_t j = 0; j < s.keys; ++j)
                if (score(q,k,mask,s,batch,row,j,x)) denominator += exp(x-maximum);
        double result = 0;
        for (std::size_t j = 0; j < s.keys; ++j) {
            if (!score(q,k,mask,s,batch,row,j,x)) continue;
            const double weight = positive ? (x == CUDART_INF ? 1.0 / double(positive) : 0.0)
                : (maximum == -CUDART_INF ? 1.0 / double(allowed) : exp(x-maximum)/denominator);
            result += weight * double(v[(batch*s.keys + j)*s.outputs + feature]);
        }
        out[i] = static_cast<float>(result);
    }
}
}
int cuda_attention_device_f32(const float* q, const float* k, const float* v,
    const float* mask, float* out, CudaAttentionShape shape, std::size_t count,
    int device, char* message, std::size_t capacity) {
    if (!count) return 0;
    int previous;
    auto status = cudaGetDevice(&previous);
    if (status == cudaSuccess) {
        status = cudaSetDevice(device);
        if (status == cudaSuccess) {
            constexpr unsigned threads = 128;
            const auto required = 1 + (count-1)/threads;
            const auto blocks = static_cast<unsigned>(required < 65535 ? required : 65535);
            attention<<<blocks,threads>>>(q,k,v,mask,out,shape,count);
            status = cudaGetLastError();
            if (status == cudaSuccess) status = cudaDeviceSynchronize();
            const auto restored = cudaSetDevice(previous);
            if (status == cudaSuccess) status = restored;
        }
    }
    if (status == cudaSuccess) return 0;
    if (message && capacity)
        std::snprintf(message, capacity, "CUDA attention: %s", cudaGetErrorString(status));
    return 1;
}
} // namespace cx::tensor
