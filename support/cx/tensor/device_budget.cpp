// SPDX-License-Identifier: Apache-2.0
#include "device_budget.hpp"
#include <mutex>
#include <new>
#include <stdexcept>
#include <utility>

namespace cx::tensor {
namespace detail {
struct DeviceBudgetState {
    const std::size_t limit;
    const BudgetResource resource;
    std::mutex mutex;
    std::size_t used = 0;

    DeviceBudgetState(std::size_t n, BudgetResource r) : limit(n), resource(r) {}
};
} // namespace detail

BudgetReservation::BudgetReservation(std::shared_ptr<detail::DeviceBudgetState> state,
                                     std::size_t bytes) noexcept
    : state_(std::move(state)), bytes_(bytes) {}

BudgetReservation::~BudgetReservation() { release(); }

BudgetReservation::BudgetReservation(BudgetReservation&& other) noexcept
    : state_(std::move(other.state_)), bytes_(std::exchange(other.bytes_, 0)) {}

BudgetReservation& BudgetReservation::operator=(BudgetReservation&& other) noexcept {
    if (this != &other) {
        release();
        state_ = std::move(other.state_);
        bytes_ = std::exchange(other.bytes_, 0);
    }
    return *this;
}

std::optional<BudgetResource> BudgetReservation::resource() const noexcept {
    if (!state_) return std::nullopt;
    return state_->resource;
}

void BudgetReservation::release() noexcept {
    if (!state_) return;
    {
        std::lock_guard<std::mutex> lock(state_->mutex);
        state_->used -= bytes_;
    }
    bytes_ = 0;
    state_.reset();
}

DeviceBudget::DeviceBudget(std::size_t limit, BudgetResource resource) {
    const bool cpu = resource.kind == BudgetResourceKind::cpu && resource.device == -1;
    const bool cuda = resource.kind == BudgetResourceKind::cuda && resource.device >= 0;
    if (!cpu && !cuda) throw std::invalid_argument("invalid budget resource");
    state_ = std::make_shared<detail::DeviceBudgetState>(limit, resource);
}

std::size_t DeviceBudget::limit() const noexcept { return state_->limit; }
BudgetResource DeviceBudget::resource() const noexcept { return state_->resource; }

std::size_t DeviceBudget::used() const {
    std::lock_guard<std::mutex> lock(state_->mutex);
    return state_->used;
}

std::size_t DeviceBudget::available() const {
    std::lock_guard<std::mutex> lock(state_->mutex);
    return state_->limit - state_->used;
}

std::optional<BudgetReservation> DeviceBudget::reserve(std::size_t bytes) const {
    std::lock_guard<std::mutex> lock(state_->mutex);
    // Subtraction avoids overflow even when the limit is SIZE_MAX.
    if (bytes > state_->limit - state_->used) return std::nullopt;
    state_->used += bytes;
    return BudgetReservation(state_, bytes);
}

BudgetedCpuBuffer::BudgetedCpuBuffer(BudgetReservation reservation, ::cx::Buffer buffer) noexcept
    : reservation_(std::move(reservation)), buffer_(std::move(buffer)) {}

BudgetedCpuBuffer& BudgetedCpuBuffer::operator=(BudgetedCpuBuffer&& other) noexcept {
    if(this != &other) {
        buffer_=std::move(other.buffer_);
        reservation_=std::move(other.reservation_);
    }
    return *this;
}

std::optional<BudgetedCpuBuffer> BudgetedCpuBuffer::allocate(
    const DeviceBudget& budget,std::size_t bytes,std::size_t max_bytes) {
    if(budget.resource()!=BudgetResource::cpu() || bytes>max_bytes) return std::nullopt;
    auto charge=budget.reserve(bytes);
    if(!charge)return std::nullopt;
    try {
        auto storage=::cx::Buffer::with_size(bytes);
        return BudgetedCpuBuffer(std::move(*charge),std::move(storage));
    } catch(const std::bad_alloc&) {return std::nullopt;}
      catch(const std::length_error&) {return std::nullopt;}
}

void BudgetedCpuBuffer::release() noexcept {
    buffer_=::cx::Buffer{};
    reservation_.release();
}

} // namespace cx::tensor
