// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "tensor.hpp"

namespace cx::tensor {
Result<int> cuda_device_count();

// Owning byte storage on one CUDA device. data() borrows the device address,
// which is valid only while this owner remains alive and allocated.
class CudaBuffer {
    void* ptr_ = nullptr;
    std::size_t size_ = 0;
    int device_ = -1;
    CudaBuffer(void* pointer,std::size_t bytes,int device) noexcept
        : ptr_(pointer),size_(bytes),device_(device) {}
    void reset_noexcept() noexcept;
public:
    CudaBuffer() noexcept=default;
    ~CudaBuffer();
    CudaBuffer(CudaBuffer&&) noexcept;
    CudaBuffer& operator=(CudaBuffer&&) noexcept;
    CudaBuffer(const CudaBuffer&)=delete;
    CudaBuffer& operator=(const CudaBuffer&)=delete;
    static Result<CudaBuffer> allocate(std::size_t bytes,int device=0,
                                       std::size_t max_bytes=default_max_bytes);
    bool valid()const noexcept{return device_>=0;}
    std::size_t size()const noexcept{return size_;}
    int device()const noexcept{return device_;}
    void* data() noexcept{return ptr_;}
    const void* data()const noexcept{return ptr_;}
    Result<void> upload(::cx::Bytes host,std::size_t offset=0);
    Result<void> download(::cx::MutableBytes host,std::size_t offset=0)const;
    Result<void> release();
};
struct CudaDeviceAccess;
class CudaTensor {
    friend struct CudaDeviceAccess;
    Layout layout_;
    CudaBuffer storage_;
    CudaTensor(Layout layout,CudaBuffer storage):layout_(std::move(layout)),storage_(std::move(storage)){}
public:
    CudaTensor()=default;
    CudaTensor(CudaTensor&&) noexcept=default;
    CudaTensor& operator=(CudaTensor&&) noexcept=default;
    CudaTensor(const CudaTensor&)=delete;
    CudaTensor& operator=(const CudaTensor&)=delete;
    static Result<CudaTensor> allocate(DType dtype, Shape shape, int device=0, std::size_t max_bytes=default_max_bytes);
    static Result<CudaTensor> from_view(TensorView,int device=0,std::size_t max_bytes=default_max_bytes);
    Result<Tensor> download(std::size_t max_bytes=default_max_bytes)const;
    bool valid()const noexcept{return storage_.valid();}
    DType dtype()const noexcept{return layout_.dtype;}
    const Shape& shape()const noexcept{return layout_.shape;}
    const Layout& layout()const noexcept{return layout_;}
    int device()const noexcept{return storage_.device();}
};
}
