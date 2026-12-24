// SPDX-License-Identifier: Apache-2.0
#include <cuda_runtime.h>
#include <cuda_fp16.h>
#include <algorithm>
#include <cstdint>
#include <cstdio>
namespace {
__global__ void rows_matmul(const float* a,const std::uint8_t* w,float* output,
                            std::size_t m,std::size_t k,std::size_t n,bool q4){
    const auto stride=std::size_t(gridDim.x)*blockDim.x;
    const auto block_bytes=q4?18u:34u;
    for(auto i=std::size_t(blockIdx.x)*blockDim.x+threadIdx.x;i<m*n;i+=stride){
        const auto row=i/n,col=i%n;
        float sum=0.0f;
        for(std::size_t j=0;j<k;++j){
            const auto base=(col*(k/32)+j/32)*block_bytes;
            const auto bits=static_cast<unsigned short>(w[base]|(unsigned(w[base+1])<<8));
            const auto scale=__half2float(__ushort_as_half(bits));
            int q;
            if(q4){
                const auto byte=w[base+2+(j%16)];
                q=int(j%32<16?byte&15:byte>>4)-8;
            }else q=int(static_cast<std::int8_t>(w[base+2+j%32]));
            sum+=a[row*k+j]*scale*float(q);
        }
        output[i]=sum;
    }
}
}
extern "C" int cx_tensor_cuda_quantized_rows_raw(const float* a,const std::uint8_t* w,
    float* output,std::size_t m,std::size_t k,std::size_t n,bool q4,int device,void* stream_handle,
    char* message,std::size_t capacity){
    if(!m||!n)return 0;
    int prior=0;
    auto status=cudaGetDevice(&prior);
    if(status==cudaSuccess)status=cudaSetDevice(device);
    if(status==cudaSuccess){
        auto stream=static_cast<cudaStream_t>(stream_handle);
        const auto blocks=static_cast<unsigned>(std::min<std::size_t>(65535,1+(m*n-1)/256));
        rows_matmul<<<blocks,256,0,stream>>>(a,w,output,m,k,n,q4);
        status=cudaGetLastError();
        if(status==cudaSuccess)status=cudaStreamSynchronize(stream);
        auto restored=cudaSetDevice(prior);if(status==cudaSuccess)status=restored;
    }
    if(status!=cudaSuccess&&capacity)std::snprintf(message,capacity,"%s",cudaGetErrorString(status));
    return status==cudaSuccess?0:1;
}
