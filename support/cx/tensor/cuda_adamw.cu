#include <cuda_runtime.h>
#include <algorithm>
#include <cmath>
#include <cstddef>
namespace {
__global__ void adamw_kernel(const float* parameters, const float* gradient,
                            const float* first, const float* second,
                            float* output, float* next_first, float* next_second,
                            int* invalid, std::size_t count, float rate,
                            float beta1, float beta2, float epsilon, float decay,
                            double correction1, double correction2) {
    const std::size_t stride = std::size_t(blockDim.x) * gridDim.x;
    for (std::size_t i = std::size_t(blockIdx.x) * blockDim.x + threadIdx.x;
         i < count; i += stride) {
        const float p = parameters[i];
        const float g = gradient[i];
        const float m0 = first[i];
        const float v0 = second[i];
        if (!isfinite(p) || !isfinite(g) || !isfinite(m0) ||
            !isfinite(v0) || v0 < 0.0f) {
            atomicExch(invalid, 1);
            continue;
        }
        const float m = beta1 * m0 + (1.0f - beta1) * g;
        const float v = beta2 * v0 + (1.0f - beta2) * (g * g);
        if (!isfinite(m) || !isfinite(v) || v < 0.0f) {
            atomicExch(invalid, 1);
            continue;
        }
        const double mhat = double(m) / correction1;
        const double vhat = double(v) / correction2;
        const double updated = double(p) * (1.0 - double(rate) * decay) -
            double(rate) * mhat / (sqrt(vhat) + double(epsilon));
        const float out = static_cast<float>(updated);
        if (!isfinite(out)) {
            atomicExch(invalid, 1);
            continue;
        }
        output[i] = out;
        next_first[i] = m;
        next_second[i] = v;
    }
}
}
extern "C" int cx_tensor_cuda_adamw_raw(const float* p,const float* g,const float* m,const float* v,
  float* out,float* next_m,float* next_v,int* invalid,std::size_t count,float rate,float b1,float b2,
  float eps,float decay,double c1,double c2){
    if(!count)return static_cast<int>(cudaSuccess);
    const auto blocks=static_cast<unsigned>(std::min<std::size_t>(65535,1+(count-1)/256));
    adamw_kernel<<<blocks,256>>>(p,g,m,v,out,next_m,next_v,invalid,count,rate,b1,b2,eps,decay,c1,c2);
    auto status=cudaGetLastError();if(status==cudaSuccess)status=cudaDeviceSynchronize();
    return static_cast<int>(status);
}
