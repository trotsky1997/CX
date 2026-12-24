// SPDX-License-Identifier: Apache-2.0
#include "cuda_adamw.hpp"

#include <cuda_runtime_api.h>
extern "C" int cx_tensor_cuda_adamw_raw(const float*,const float*,const float*,const float*,
    float*,float*,float*,int*,std::size_t,float,float,float,float,float,double,double);

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace cx::tensor {
namespace {
using Code = CudaAdamWErrorCode;

void check_cuda(cudaError_t status, const char* operation) {
    if (status != cudaSuccess) {
        throw CudaAdamWError(Code::cuda_failure, operation);
    }
}

class DeviceScope {
    int previous_ = -1;
    bool changed_ = false;
public:
    explicit DeviceScope(int device) {
        check_cuda(cudaGetDevice(&previous_), "cudaGetDevice failed");
        if (previous_ != device) {
            check_cuda(cudaSetDevice(device), "cudaSetDevice failed");
            changed_ = true;
        }
    }
    ~DeviceScope() { if (changed_) (void)cudaSetDevice(previous_); }
    DeviceScope(const DeviceScope&) = delete;
    DeviceScope& operator=(const DeviceScope&) = delete;
};

CudaBuffer allocate_buffer(std::size_t bytes, int device) {
    // The requested byte count has already been checked for overflow.
    auto result = CudaBuffer::allocate(bytes, device, bytes);
    if (!result) throw CudaAdamWError(Code::cuda_failure, "CUDA buffer allocation failed");
    return std::move(result.value());
}

void validate_rate(float rate) {
    if (!std::isfinite(rate) || rate < 0.0f)
        throw CudaAdamWError(Code::invalid_argument, "invalid learning rate");
}

void validate_hyperparameters(float rate, float beta1, float beta2,
                              float epsilon, float decay) {
    validate_rate(rate);
    if (!std::isfinite(beta1) || beta1 < 0.0f || beta1 >= 1.0f ||
        !std::isfinite(beta2) || beta2 < 0.0f || beta2 >= 1.0f ||
        !std::isfinite(epsilon) || epsilon <= 0.0f ||
        !std::isfinite(decay) || decay < 0.0f)
        throw CudaAdamWError(Code::invalid_argument, "invalid AdamW hyperparameters");
}

// Each thread writes only newly allocated storage. The flag is shared by all
// threads and records invalid inputs or non-finite arithmetic results.
} // namespace

CudaAdamW::CudaAdamW(CudaBuffer first, CudaBuffer second, std::size_t count,
                     int device, float learning_rate, float beta1, float beta2,
                     float epsilon, float weight_decay) noexcept
    : first_(std::move(first)), second_(std::move(second)), count_(count),
      device_(device), learning_rate_(learning_rate), beta1_(beta1),
      beta2_(beta2), epsilon_(epsilon), weight_decay_(weight_decay) {}

CudaAdamW CudaAdamW::create(std::size_t count, float rate, int device,
                          float beta1, float beta2, float epsilon, float decay) {
    validate_hyperparameters(rate, beta1, beta2, epsilon, decay);
    if (count > std::numeric_limits<std::size_t>::max() / sizeof(float))
        throw CudaAdamWError(Code::size_overflow, "AdamW buffer size overflow");
    if (device < 0) throw CudaAdamWError(Code::invalid_argument, "invalid CUDA device");
    DeviceScope scope(device);
    const std::size_t bytes = count * sizeof(float);
    auto first = allocate_buffer(bytes, device);
    auto second = allocate_buffer(bytes, device);
    if (bytes) {
        check_cuda(cudaMemset(first.data(), 0, bytes), "initialize first moment failed");
        check_cuda(cudaMemset(second.data(), 0, bytes), "initialize second moment failed");
        check_cuda(cudaDeviceSynchronize(), "initialize moments failed");
    }
    return CudaAdamW(std::move(first), std::move(second), count, device,
                     rate, beta1, beta2, epsilon, decay);
}

CudaBuffer CudaAdamW::step(const CudaBuffer& parameters, const CudaBuffer& gradient) {
    return step(parameters, gradient, learning_rate_);
}

CudaBuffer CudaAdamW::step(const CudaBuffer& parameters, const CudaBuffer& gradient,
                           float rate) {
    validate_rate(rate);
    if (!first_.valid() || !second_.valid())
        throw CudaAdamWError(Code::invalid_argument, "uninitialized AdamW state");
    const std::size_t bytes = count_ * sizeof(float);
    if (!parameters.valid() || !gradient.valid() || parameters.device() != device_ ||
        gradient.device() != device_ || parameters.size() != bytes || gradient.size() != bytes)
        throw CudaAdamWError(Code::invalid_argument, "AdamW input size or device mismatch");
    if (step_ == std::numeric_limits<std::size_t>::max())
        throw CudaAdamWError(Code::size_overflow, "AdamW step count overflow");
    const std::size_t next_step = step_ + 1;
    const double correction1 = 1.0 - std::pow(double(beta1_), double(next_step));
    const double correction2 = 1.0 - std::pow(double(beta2_), double(next_step));
    DeviceScope scope(device_);
    auto output = allocate_buffer(bytes, device_);
    auto next_first = allocate_buffer(bytes, device_);
    auto next_second = allocate_buffer(bytes, device_);
    if (count_) {
        auto invalid = allocate_buffer(sizeof(int), device_);
        check_cuda(cudaMemset(invalid.data(), 0, sizeof(int)), "initialize error flag failed");
        check_cuda(static_cast<cudaError_t>(cx_tensor_cuda_adamw_raw(
            static_cast<const float*>(parameters.data()),static_cast<const float*>(gradient.data()),
            static_cast<const float*>(first_.data()),static_cast<const float*>(second_.data()),
            static_cast<float*>(output.data()),static_cast<float*>(next_first.data()),
            static_cast<float*>(next_second.data()),static_cast<int*>(invalid.data()),
            count_,rate,beta1_,beta2_,epsilon_,weight_decay_,correction1,correction2)),"AdamW kernel execution failed");
        int flag = 0;
        check_cuda(cudaMemcpy(&flag, invalid.data(), sizeof(flag), cudaMemcpyDeviceToHost),
                   "read AdamW error flag failed");
        if (flag) throw CudaAdamWError(Code::non_finite, "non-finite AdamW input or result");
    }
    first_ = std::move(next_first);
    second_ = std::move(next_second);
    step_ = next_step;
    return output;
}

} // namespace cx::tensor
