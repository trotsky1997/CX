// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cuda_buffer.hpp"
#include "cuda_stream.hpp"
namespace cx::tensor {
struct CudaDeviceAccess {
    static const void* data(const CudaTensor& tensor) noexcept {return tensor.storage_.data();}
    static void* data(CudaTensor& tensor) noexcept {return tensor.storage_.data();}
    static void* stream(const CudaStream& stream) noexcept {return stream.handle_;}
};
}
