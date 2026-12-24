#include <cuda_runtime.h>
#include <algorithm>
#include <cstdint>
#include <cstdio>
namespace {
__global__ void gather(const float* input,float* output,std::size_t axis_size,std::size_t inner,
                       const std::int64_t* indices,std::size_t index_count,std::size_t count){
    auto stride=std::size_t(gridDim.x)*blockDim.x;
    auto width=index_count*inner;
    for(auto i=std::size_t(blockIdx.x)*blockDim.x+threadIdx.x;i<count;i+=stride){
        const auto outer=i/width,j=i%width;
        output[i]=input[(outer*axis_size+std::size_t(indices[j/inner]))*inner+j%inner];
    }
}
}
extern "C" int cx_tensor_cuda_index_select_raw(const float* input,float* output,std::size_t axis,
    std::size_t inner,const std::int64_t* indices,std::size_t n,std::size_t count,int device,
    char* message,std::size_t capacity){
    if(!count)return 0;
    int prior=0;auto status=cudaGetDevice(&prior);
    if(status==cudaSuccess)status=cudaSetDevice(device);
    if(status==cudaSuccess){
        const auto blocks=static_cast<unsigned>(std::min<std::size_t>(65535,1+(count-1)/256));
        gather<<<blocks,256>>>(input,output,axis,inner,indices,n,count);
        status=cudaGetLastError();
        if(status==cudaSuccess)status=cudaDeviceSynchronize();
        auto restored=cudaSetDevice(prior);if(status==cudaSuccess)status=restored;
    }
    if(status!=cudaSuccess&&capacity)std::snprintf(message,capacity,"%s",cudaGetErrorString(status));
    return status==cudaSuccess?0:1;
}
