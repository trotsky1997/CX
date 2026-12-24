// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "device_budget.hpp"

#include <cx/compile_device_selection.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace cx::tensor {

namespace detail {
struct CancelState;
struct CoordinatorState;
struct LeaseSlot;
} // namespace detail

// Cooperative local cancellation token for budget requests and active leases.
class CancelToken {
    std::shared_ptr<detail::CancelState> state_;
    friend class CancelSource;
    friend class CompileDeviceBudgetCoordinator;
    explicit CancelToken(std::shared_ptr<detail::CancelState> state) noexcept;
public:
    CancelToken() noexcept = default;
    bool valid() const noexcept { return static_cast<bool>(state_); }
    bool is_cancelled() const noexcept;
};

// Signals cancellation to future requests and any active leases attached to its token.
class CancelSource {
    std::shared_ptr<detail::CancelState> state_;
public:
    CancelSource();
    CancelToken token() const noexcept { return CancelToken(state_); }
    void cancel() noexcept;
    bool is_cancelled() const noexcept;
};

enum class BudgetLeaseOwner {
    tensor,
    compile_stage,
};

enum class BudgetLeaseState {
    empty,
    active,
    released,
    cancelled,
};

enum class BudgetAcquireStatus {
    acquired,
    fell_back_to_cpu,
    denied_capacity,
    denied_unavailable_resource,
    denied_invalid_request,
    cancelled,
};

struct ResolvedCompileDevice {
    bool valid = false;
    bool is_gpu_target = false;
    BudgetResource resource = BudgetResource::cpu();
    std::string reason;
};

// Pure mapping from structured CompileDeviceSelection to a BudgetResource.
// Performs no hardware discovery or compiler invocation.
ResolvedCompileDevice resolve_compile_device_resource(
    const ::cx::CompileDeviceSelection& selection,
    int default_cuda_device = 0);

struct TensorBudgetRequest {
    BudgetResource resource = BudgetResource::cpu();
    std::size_t bytes = 0;
    std::string label;
    bool allow_cpu_fallback = false;
    CancelToken cancel_token;
};

struct CompileStageBudgetRequest {
    ::cx::CompileDeviceSelection selection;
    std::size_t bytes = 0;
    std::string stage_name;
    int preferred_cuda_device = 0;
    bool allow_cpu_fallback = false;
    CancelToken cancel_token;
};

struct BudgetLeaseInfo {
    std::uint64_t id = 0;
    BudgetLeaseOwner owner = BudgetLeaseOwner::tensor;
    BudgetLeaseState state = BudgetLeaseState::empty;
    BudgetResource requested_resource = BudgetResource::cpu();
    BudgetResource granted_resource = BudgetResource::cpu();
    std::size_t requested_bytes = 0;
    std::size_t reserved_bytes = 0;
    std::string label;
};

// Move-only RAII lease owning a real DeviceBudget charge coordinated across
// CX Tensor and compiler stage requests. Destroying an active lease releases
// its bytes back to the shared DeviceBudget.
class BudgetLease {
    friend class CompileDeviceBudgetCoordinator;
    std::shared_ptr<detail::CoordinatorState> state_;
    std::shared_ptr<detail::LeaseSlot> slot_;

    BudgetLease(std::shared_ptr<detail::CoordinatorState> state,
                std::shared_ptr<detail::LeaseSlot> slot) noexcept;
public:
    BudgetLease() noexcept = default;
    ~BudgetLease();
    BudgetLease(const BudgetLease&) = delete;
    BudgetLease& operator=(const BudgetLease&) = delete;
    BudgetLease(BudgetLease&&) noexcept;
    BudgetLease& operator=(BudgetLease&&) noexcept;

    std::uint64_t id() const noexcept;
    bool valid() const noexcept { return static_cast<bool>(slot_); }
    bool active() const;
    bool released() const;
    bool cancelled() const;
    BudgetLeaseState state() const;
    BudgetLeaseOwner owner() const noexcept;
    std::size_t size() const;
    std::size_t requested_bytes() const noexcept;
    std::optional<BudgetResource> resource() const noexcept;
    std::optional<BudgetResource> requested_resource() const noexcept;
    std::string label() const;
    bool cancellation_requested() const noexcept;

    void release() noexcept;
    bool cancel() noexcept;
};

struct BudgetAcquireResult {
    BudgetAcquireStatus status = BudgetAcquireStatus::denied_invalid_request;
    std::optional<BudgetLease> lease;
    BudgetResource requested_resource = BudgetResource::cpu();
    std::optional<BudgetResource> granted_resource;
    std::size_t requested_bytes = 0;
    std::string reason;

    bool ok() const noexcept {
        return status == BudgetAcquireStatus::acquired ||
               status == BudgetAcquireStatus::fell_back_to_cpu;
    }
    bool fell_back() const noexcept {
        return status == BudgetAcquireStatus::fell_back_to_cpu;
    }
    bool denied() const noexcept {
        return status == BudgetAcquireStatus::denied_capacity ||
               status == BudgetAcquireStatus::denied_unavailable_resource ||
               status == BudgetAcquireStatus::denied_invalid_request;
    }
};

// Explicit local owning coordinator sharing DeviceBudget instances across
// CX Tensor reservations and caller-provided compiler GPU stage requests.
class CompileDeviceBudgetCoordinator {
    std::shared_ptr<detail::CoordinatorState> state_;

    BudgetAcquireResult reserve_internal(
        BudgetLeaseOwner owner,
        BudgetResource requested_resource,
        std::size_t bytes,
        std::string label,
        bool allow_cpu_fallback,
        CancelToken cancel_token);
public:
    explicit CompileDeviceBudgetCoordinator(
        DeviceBudget cpu_budget,
        std::vector<DeviceBudget> cuda_budgets = {});

    static CompileDeviceBudgetCoordinator create(
        std::size_t cpu_limit,
        std::vector<std::pair<int, std::size_t>> cuda_limits = {});

    ~CompileDeviceBudgetCoordinator() = default;
    CompileDeviceBudgetCoordinator(const CompileDeviceBudgetCoordinator&) = delete;
    CompileDeviceBudgetCoordinator& operator=(const CompileDeviceBudgetCoordinator&) = delete;
    CompileDeviceBudgetCoordinator(CompileDeviceBudgetCoordinator&&) noexcept = default;
    CompileDeviceBudgetCoordinator& operator=(CompileDeviceBudgetCoordinator&&) noexcept = default;

    BudgetAcquireResult reserve_tensor(const TensorBudgetRequest& request);
    BudgetAcquireResult reserve_tensor(
        std::size_t bytes,
        BudgetResource resource = BudgetResource::cpu(),
        bool allow_cpu_fallback = false,
        std::string label = {},
        CancelToken cancel_token = {});

    BudgetAcquireResult reserve_compile_stage(const CompileStageBudgetRequest& request);

    bool cancel(std::uint64_t lease_id) noexcept;
    std::size_t cancel_owner(BudgetLeaseOwner owner) noexcept;
    std::size_t cancel_all() noexcept;

    bool has_resource(BudgetResource resource) const;
    std::optional<DeviceBudget> budget_for(BudgetResource resource) const;
    std::vector<BudgetResource> resources() const;
    std::optional<std::size_t> limit(BudgetResource resource) const;
    std::optional<std::size_t> used(BudgetResource resource) const;
    std::optional<std::size_t> available(BudgetResource resource) const;

    std::size_t active_lease_count() const;
    std::size_t active_lease_count(BudgetLeaseOwner owner) const;
    std::size_t active_bytes(BudgetLeaseOwner owner, BudgetResource resource) const;
    std::vector<BudgetLeaseInfo> active_leases() const;
};

} // namespace cx::tensor
