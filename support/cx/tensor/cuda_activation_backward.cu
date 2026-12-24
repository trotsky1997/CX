// SPDX-License-Identifier: Apache-2.0
#include <cuda_runtime.h>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>

namespace {
__device__ float sigmoid_value(float x) {
    const float e = expf(-fabsf(x));
    return x >= 0.0f ? 1.0f / (1.0f + e) : e / (1.0f + e);
}

__device__ float activation_derivative(float x, int op) {
    if (isnan(x)) return x;
    switch (op) {
    case 0:
        return x > 0.0f ? 1.0f : 0.0f;
    case 1: {
        const float e = expf(-fabsf(x));
        const float d = 1.0f + e;
        return e / (d * d);
    }
    case 2: {
        const float t = tanhf(x);
        return 1.0f - t * t;
    }
    case 3: {
        if (isinf(x)) return x > 0.0f ? 1.0f : -0.0f;
        const float s = sigmoid_value(x);
        const float e = expf(-fabsf(x));
        const float d = 1.0f + e;
        return s + (x * (e / (d * d)));
    }
    case 4: {
        if (isinf(x)) return x > 0.0f ? 1.0f : -0.0f;
        constexpr float inv_sqrt_two = 0.7071067811865475f;
        constexpr float inv_sqrt_two_pi = 0.3989422804014327f;
        const float cdf = 0.5f * erfcf(-x * inv_sqrt_two);
        const float pdf = inv_sqrt_two_pi * expf((-0.5f * x) * x);
        return cdf + x * pdf;
    }
    }
    return nanf("");
}

__global__ void backward_kernel(const float* input, const float* upstream,
                                float* output, std::size_t count,
                                int op) {
    const std::size_t stride = std::size_t(gridDim.x) * blockDim.x;
    std::size_t i = std::size_t(blockIdx.x) * blockDim.x + threadIdx.x;
    while (i < count) {
        output[i] = upstream[i] * activation_derivative(input[i], op);
        if (count - i <= stride) break;
        i += stride;
    }
}


struct DeviceScope {
    int previous=-1;
    bool changed=false;
    ~DeviceScope(){if(changed) cudaSetDevice(previous);}
};
}
extern "C" int cx_tensor_cuda_activation_backward_device_raw(
    const void* input,const void* upstream,void* output,std::size_t count,
    int op,int device,void* stream,char* message,std::size_t capacity) {
    auto report=[&](cudaError_t status,const char* context) {
        if(status==cudaSuccess)return false;
        if(message && capacity)std::snprintf(message,capacity,"%s: %s",context,cudaGetErrorString(status));
        return true;
    };
    DeviceScope scope;
    if(report(cudaGetDevice(&scope.previous),"cudaGetDevice"))return 1;
    if(scope.previous!=device) {
        if(report(cudaSetDevice(device),"cudaSetDevice"))return 1;
        scope.changed=true;
    }
    if(!count)return 0;
    constexpr unsigned threads=256;
    const auto blocks=static_cast<unsigned>(std::min<std::size_t>(65535,1+(count-1)/threads));
    backward_kernel<<<blocks,threads,0,static_cast<cudaStream_t>(stream)>>>(
        static_cast<const float*>(input),static_cast<const float*>(upstream),static_cast<float*>(output),count,op);
    return report(cudaGetLastError(),"CUDA activation backward launch")?1:0;
}
