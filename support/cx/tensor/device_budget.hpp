// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cuda_buffer.hpp"
#include <cstddef>
#include <memory>
#include <optional>

namespace cx::tensor {

// A budget accounts for bytes on one resource. CUDA labels identify a device.
enum class BudgetResourceKind { cpu, cuda };

struct BudgetResource {
    BudgetResourceKind kind = BudgetResourceKind::cpu;
    int device = -1;

    static constexpr BudgetResource cpu() noexcept { return {}; }
    static constexpr BudgetResource cuda(int device) noexcept {
        return {BudgetResourceKind::cuda, device};
    }
    friend constexpr bool operator==(BudgetResource, BudgetResource) = default;
};

namespace detail { struct DeviceBudgetState; }

// Move-only ownership of a charge. The shared state outlives every handle and
// reservation that refers to it. Releasing an empty reservation is harmless.
class BudgetReservation {
    friend class DeviceBudget;
    std::shared_ptr<detail::DeviceBudgetState> state_;
    std::size_t bytes_ = 0;

    BudgetReservation(std::shared_ptr<detail::DeviceBudgetState>, std::size_t) noexcept;
public:
    BudgetReservation() noexcept = default;
    ~BudgetReservation();
    BudgetReservation(const BudgetReservation&) = delete;
    BudgetReservation& operator=(const BudgetReservation&) = delete;
    BudgetReservation(BudgetReservation&&) noexcept;
    BudgetReservation& operator=(BudgetReservation&&) noexcept;

    bool valid() const noexcept { return static_cast<bool>(state_); }
    std::size_t size() const noexcept { return bytes_; }
    std::optional<BudgetResource> resource() const noexcept;
    void release() noexcept;
};

// Copies share a fixed limit and synchronized accounting. A zero-byte charge
// is valid, including when the budget is full. Failed reservations leave the
// accounting unchanged. Construction rejects invalid resource labels.
class DeviceBudget {
    std::shared_ptr<detail::DeviceBudgetState> state_;
public:
    explicit DeviceBudget(std::size_t limit, BudgetResource resource = BudgetResource::cpu());
    DeviceBudget(const DeviceBudget&) noexcept = default;
    DeviceBudget& operator=(const DeviceBudget&) noexcept = default;

    std::size_t limit() const noexcept;
    std::size_t used() const;
    std::size_t available() const;
    BudgetResource resource() const noexcept;
    std::optional<BudgetReservation> reserve(std::size_t bytes) const;
};

// CPU bytes and charge share one move-only lifetime. The charge precedes
// allocation and is returned only after storage is relinquished.
class BudgetedCpuBuffer {
    BudgetReservation reservation_;
    ::cx::Buffer buffer_;
    BudgetedCpuBuffer(BudgetReservation reservation, ::cx::Buffer buffer) noexcept;
public:
    BudgetedCpuBuffer() noexcept = default;
    ~BudgetedCpuBuffer() = default;
    BudgetedCpuBuffer(const BudgetedCpuBuffer&) = delete;
    BudgetedCpuBuffer& operator=(const BudgetedCpuBuffer&) = delete;
    BudgetedCpuBuffer(BudgetedCpuBuffer&&) noexcept = default;
    BudgetedCpuBuffer& operator=(BudgetedCpuBuffer&&) noexcept;

    // Charges exact logical CPU byte count. Invalid resource, capacity, or
    // host allocation failure returns empty; a zero-byte owner is valid.
    static std::optional<BudgetedCpuBuffer> allocate(
        const DeviceBudget&, std::size_t bytes, std::size_t max_bytes=default_max_bytes);
    bool valid() const noexcept { return reservation_.valid(); }
    std::size_t size() const noexcept { return buffer_.size(); }
    ::cx::MutableBytes bytes() & noexcept { return buffer_.bytes(); }
    ::cx::Bytes bytes() const & noexcept { return buffer_.bytes(); }
    ::cx::MutableBytes bytes() && = delete;
    ::cx::Bytes bytes() const && = delete;
    void release() noexcept;
};

// Owns a CUDA allocation and its budget charge. The charge is acquired before
// allocation and is returned on allocation failure. Explicit release retains
// the charge if CUDA reports a release failure.
class BudgetedCudaBuffer {
    BudgetReservation reservation_;
    CudaBuffer buffer_;

    BudgetedCudaBuffer(BudgetReservation reservation, CudaBuffer buffer) noexcept;
public:
    BudgetedCudaBuffer() noexcept = default;
    ~BudgetedCudaBuffer() = default;
    BudgetedCudaBuffer(const BudgetedCudaBuffer&) = delete;
    BudgetedCudaBuffer& operator=(const BudgetedCudaBuffer&) = delete;
    BudgetedCudaBuffer(BudgetedCudaBuffer&&) noexcept = default;
    BudgetedCudaBuffer& operator=(BudgetedCudaBuffer&&) noexcept;

    // Returns empty for a mismatched resource, insufficient budget, or CUDA
    // allocation failure. max_bytes is also passed through to CudaBuffer.
    static std::optional<BudgetedCudaBuffer> allocate(
        const DeviceBudget&, std::size_t bytes, int device = 0,
        std::size_t max_bytes = default_max_bytes);

    bool valid() const noexcept { return buffer_.valid(); }
    std::size_t size() const noexcept { return buffer_.size(); }
    int device() const noexcept { return buffer_.device(); }
    void* data() noexcept { return buffer_.data(); }
    const void* data() const noexcept { return buffer_.data(); }
    Result<void> upload(::cx::Bytes host, std::size_t offset = 0) {
        return buffer_.upload(host, offset);
    }
    Result<void> download(::cx::MutableBytes host, std::size_t offset = 0) const {
        return buffer_.download(host, offset);
    }
    Result<void> release();
};

} // namespace cx::tensor
