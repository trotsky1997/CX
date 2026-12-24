#include "device_budget.hpp"
#include <utility>
namespace cx::tensor {
BudgetedCudaBuffer::BudgetedCudaBuffer(BudgetReservation reservation,
                                       CudaBuffer buffer) noexcept
    : reservation_(std::move(reservation)), buffer_(std::move(buffer)) {}

BudgetedCudaBuffer& BudgetedCudaBuffer::operator=(BudgetedCudaBuffer&& other) noexcept {
    if (this != &other) {
        // Dispose of the old allocation before returning its charge.
        buffer_ = std::move(other.buffer_);
        reservation_ = std::move(other.reservation_);
    }
    return *this;
}

std::optional<BudgetedCudaBuffer> BudgetedCudaBuffer::allocate(
    const DeviceBudget& budget, std::size_t bytes, int device, std::size_t max_bytes) {
    if (device < 0 || budget.resource() != BudgetResource::cuda(device) || bytes > max_bytes)
        return std::nullopt;
    auto reservation = budget.reserve(bytes);
    if (!reservation) return std::nullopt;
    auto allocation = CudaBuffer::allocate(bytes, device, max_bytes);
    if (!allocation) return std::nullopt;
    return BudgetedCudaBuffer(std::move(*reservation), std::move(allocation.value()));
}

Result<void> BudgetedCudaBuffer::release() {
    auto result = buffer_.release();
    if (result) reservation_.release();
    return result;
}

} // namespace cx::tensor
