#include <cuda_runtime.h>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
namespace {
struct Allocation {
    float* p=nullptr;
    ~Allocation(){if(p)cudaFree(p);}
};
__global__ void normalize(const float* input,const float* scale,const float* bias,float* mean,
    float* variance,float* output,std::size_t n,std::size_t c,std::size_t spatial,float epsilon,
    bool training,int* invalid){
    __shared__ double mu,denom;
    for(std::size_t channel=blockIdx.x;channel<c;channel+=gridDim.x){
        if(threadIdx.x==0){
            double m=mean[channel],v=variance[channel];
            if(training){
                m=0;double m2=0;std::size_t seen=0;
                for(std::size_t batch=0;batch<n;++batch)for(std::size_t i=0;i<spatial;++i){
                    const double x=input[(batch*c+channel)*spatial+i],delta=x-m;
                    m+=delta/static_cast<double>(++seen);m2+=delta*(x-m);
                }
                v=m2/static_cast<double>(seen);mean[channel]=static_cast<float>(m);variance[channel]=static_cast<float>(v);
                m=mean[channel];v=variance[channel];
            }
            mu=m;denom=sqrt(v+static_cast<double>(epsilon));
            if(denom==0)atomicExch(invalid,1);
        }
        __syncthreads();
        if(denom!=0)for(std::size_t i=threadIdx.x;i<n*spatial;i+=blockDim.x){
            const auto offset=((i/spatial)*c+channel)*spatial+i%spatial;
            output[offset]=static_cast<float>((input[offset]-mu)/denom*scale[channel]+bias[channel]);
        }
        __syncthreads();
    }
}
}
extern "C" int cx_tensor_cuda_batch_norm_raw(const float* input,const float* scale,const float* bias,float* mean,
    float* variance,float* output,std::size_t n,std::size_t c,std::size_t spatial,float epsilon,bool training,char* message,std::size_t capacity){
    Allocation x,s,b,m,v,y;int* invalid=nullptr;
    struct InvalidOwner {int*& p;~InvalidOwner(){if(p)cudaFree(p);}} invalid_owner{invalid};
    const auto bytes=n*c*spatial*sizeof(float),parameters=c*sizeof(float);
    auto ok=[&](cudaError_t status,const char* cause){
        if(status==cudaSuccess)return true;
        if(message&&capacity)std::snprintf(message,capacity,"%s: %s",cause,cudaGetErrorString(status));return false;
    };
    auto alloc=[&](Allocation& a,std::size_t len){return ok(cudaMalloc(reinterpret_cast<void**>(&a.p),len),"cudaMalloc");};
    auto upload=[&](Allocation& a,const float* h,std::size_t len){return ok(cudaMemcpy(a.p,h,len,cudaMemcpyHostToDevice),"cudaMemcpy input");};
    if(!alloc(x,bytes)||!alloc(y,bytes)||!alloc(s,parameters)||!alloc(b,parameters)||!alloc(m,parameters)||!alloc(v,parameters)||
        !ok(cudaMalloc(reinterpret_cast<void**>(&invalid),sizeof(int)),"cudaMalloc status")||
        !ok(cudaMemset(invalid,0,sizeof(int)),"cudaMemset status")||!upload(x,input,bytes)||!upload(s,scale,parameters)||
        !upload(b,bias,parameters)||(!training&&(!upload(m,mean,parameters)||!upload(v,variance,parameters))))return 1;
    normalize<<<static_cast<unsigned>(std::min<std::size_t>(c,65535)),256>>>(x.p,s.p,b.p,m.p,v.p,y.p,n,c,spatial,epsilon,training,invalid);
    int bad=0;
    if(!ok(cudaGetLastError(),"batch norm kernel")||!ok(cudaMemcpy(&bad,invalid,sizeof(int),cudaMemcpyDeviceToHost),"batch norm status"))return 1;
    if(bad){if(message&&capacity)std::snprintf(message,capacity,"Zero variance requires positive epsilon");return 2;}
    if(!ok(cudaMemcpy(output,y.p,bytes,cudaMemcpyDeviceToHost),"download normalized output")||
        (training&&(!ok(cudaMemcpy(mean,m.p,parameters,cudaMemcpyDeviceToHost),"download mean")||
                    !ok(cudaMemcpy(variance,v.p,parameters,cudaMemcpyDeviceToHost),"download variance"))))return 1;
    return 0;
}
