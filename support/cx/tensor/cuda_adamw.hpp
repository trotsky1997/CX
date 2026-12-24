// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cuda_buffer.hpp"

#include <cstddef>
#include <stdexcept>

namespace cx::tensor {

enum class CudaAdamWErrorCode {
    invalid_argument,
    non_finite,
    size_overflow,
    cuda_failure
};

class CudaAdamWError : public std::runtime_error {
    CudaAdamWErrorCode code_;
public:
    CudaAdamWError(CudaAdamWErrorCode code, const char* message)
        : std::runtime_error(message), code_(code) {}
    CudaAdamWErrorCode code() const noexcept { return code_; }
};

// Functional AdamW over contiguous device F32 storage. Each input buffer
// contains exactly count() floats on device(). Successful steps return a new
// owning buffer and replace both moments. Failed steps leave state unchanged.
// Errors are reported by CudaAdamWError. Input buffers are borrowed.
class CudaAdamW {
    CudaBuffer first_;
    CudaBuffer second_;
    std::size_t count_;
    std::size_t step_ = 0;
    int device_;
    float learning_rate_;
    float beta1_;
    float beta2_;
    float epsilon_;
    float weight_decay_;

    CudaAdamW(CudaBuffer first, CudaBuffer second, std::size_t count,
              int device, float learning_rate, float beta1, float beta2,
              float epsilon, float weight_decay) noexcept;
public:
    CudaAdamW(const CudaAdamW&) = delete;
    CudaAdamW& operator=(const CudaAdamW&) = delete;
    CudaAdamW(CudaAdamW&&) noexcept = default;
    CudaAdamW& operator=(CudaAdamW&&) noexcept = default;

    static CudaAdamW create(std::size_t count, float learning_rate,
                            int device = 0, float beta1 = 0.9f,
                            float beta2 = 0.999f, float epsilon = 1e-8f,
                            float weight_decay = 0.0f);

    CudaBuffer step(const CudaBuffer& parameters, const CudaBuffer& gradient);
    CudaBuffer step(const CudaBuffer& parameters, const CudaBuffer& gradient,
                    float learning_rate);

    std::size_t count() const noexcept { return count_; }
    int device() const noexcept { return device_; }
    std::size_t step_count() const noexcept { return step_; }
    // Borrowed references remain valid until the next successful step,
    // move assignment, or destruction.
    const CudaBuffer& first_moment() const & noexcept { return first_; }
    const CudaBuffer& second_moment() const & noexcept { return second_; }
    const CudaBuffer& first_moment() const && = delete;
    const CudaBuffer& second_moment() const && = delete;
};

} // namespace cx::tensor
