// SPDX-License-Identifier: Apache-2.0
#include "compile_device_budget.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <charconv>
#include <mutex>
#include <stdexcept>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace cx::tensor {

namespace {

bool is_valid_resource_label(BudgetResource resource) noexcept {
    if (resource.kind == BudgetResourceKind::cpu) {
        return resource.device == -1;
    }
    return resource.device >= 0;
}

std::string normalize_ascii(std::string_view input) {
    std::size_t first = 0;
    while (first < input.size() &&
           std::isspace(static_cast<unsigned char>(input[first]))) {
        ++first;
    }
    std::size_t last = input.size();
    while (last > first &&
           std::isspace(static_cast<unsigned char>(input[last - 1]))) {
        --last;
    }
    std::string out;
    out.reserve(last - first);
    for (std::size_t i = first; i < last; ++i) {
        out.push_back(static_cast<char>(
            std::tolower(static_cast<unsigned char>(input[i]))));
    }
    return out;
}

std::optional<int> parse_non_negative_int(std::string_view text) noexcept {
    if (text.empty()) {
        return std::nullopt;
    }
    int value = -1;
    const char* begin = text.data();
    const char* end = text.data() + text.size();
    auto [ptr, ec] = std::from_chars(begin, end, value);
    if (ec != std::errc{} || ptr != end || value < 0) {
        return std::nullopt;
    }
    return value;
}

ResolvedCompileDevice parse_explicit_device(std::string_view raw,
                                            int default_cuda_device) {
    const std::string token = normalize_ascii(raw);
    if (token == "cpu" || token == "host") {
        return {true, false, BudgetResource::cpu(), {}};
    }
    if (token == "cuda" || token == "gpu") {
        if (default_cuda_device < 0) {
            return {false, true, BudgetResource::cpu(),
                    "negative CUDA device index"};
        }
        return {true, true, BudgetResource::cuda(default_cuda_device), {}};
    }

    const std::size_t colon = token.find(':');
    if (colon != std::string::npos) {
        const std::string_view prefix(token.data(), colon);
        const std::string_view suffix = normalize_ascii(
            std::string_view(token).substr(colon + 1));
        if (prefix == "cuda" || prefix == "gpu") {
            // Copy normalized suffix before passing to from_chars.
            const std::string idx_text = normalize_ascii(
                std::string_view(token).substr(colon + 1));
            const auto index = parse_non_negative_int(idx_text);
            if (!index.has_value()) {
                return {false, true, BudgetResource::cpu(),
                        "invalid CUDA device index in selection"};
            }
            return {true, true, BudgetResource::cuda(*index), {}};
        }
        if (prefix == "cpu" || prefix == "host") {
            return {false, false, BudgetResource::cpu(),
                    "invalid CPU device qualifier in selection"};
        }
    }

    return {false, false, BudgetResource::cpu(),
            "unsupported compile device selection"};
}

std::optional<ResolvedCompileDevice> try_parse_backend_hint(
    std::string_view raw,
    int default_cuda_device) {
    const std::string token = normalize_ascii(raw);
    if (token.empty()) {
        return std::nullopt;
    }
    if (token == "cpu" || token == "host") {
        return ResolvedCompileDevice{true, false, BudgetResource::cpu(), {}};
    }
    if (token == "cuda" || token == "gpu" || token == "nvptx" ||
        token == "ptx" || token == "cubin") {
        if (default_cuda_device < 0) {
            return ResolvedCompileDevice{
                false, true, BudgetResource::cpu(),
                "negative CUDA device index"};
        }
        return ResolvedCompileDevice{
            true, true, BudgetResource::cuda(default_cuda_device), {}};
    }
    return std::nullopt;
}

} // namespace

namespace detail {

struct LeaseSlot {
    std::uint64_t id = 0;
    BudgetLeaseOwner owner = BudgetLeaseOwner::tensor;
    BudgetResource requested_resource = BudgetResource::cpu();
    BudgetResource granted_resource = BudgetResource::cpu();
    std::size_t requested_bytes = 0;
    std::string label;
    CancelToken cancel_token;
    BudgetLeaseState state = BudgetLeaseState::active;
    BudgetReservation reservation;
};

struct CoordinatorState {
    DeviceBudget cpu_budget;
    std::unordered_map<int, DeviceBudget> cuda_budgets;
    std::vector<int> cuda_device_order;
    mutable std::mutex mu;
    std::uint64_t next_id = 1;
    std::unordered_map<std::uint64_t, std::shared_ptr<LeaseSlot>> active_slots;

    CoordinatorState(DeviceBudget cpu,
                     std::unordered_map<int, DeviceBudget> cuda_map,
                     std::vector<int> cuda_order)
        : cpu_budget(std::move(cpu)),
          cuda_budgets(std::move(cuda_map)),
          cuda_device_order(std::move(cuda_order)) {}

    std::optional<DeviceBudget> find_budget_unlocked(BudgetResource resource) const {
        if (!is_valid_resource_label(resource)) {
            return std::nullopt;
        }
        if (resource.kind == BudgetResourceKind::cpu) {
            return cpu_budget;
        }
        auto it = cuda_budgets.find(resource.device);
        if (it == cuda_budgets.end()) {
            return std::nullopt;
        }
        return it->second;
    }

    bool cancel_by_id(std::uint64_t id) noexcept {
        std::lock_guard<std::mutex> lock(mu);
        auto it = active_slots.find(id);
        if (it == active_slots.end()) {
            return false;
        }
        auto slot = it->second;
        active_slots.erase(it);
        if (slot->state == BudgetLeaseState::active) {
            slot->state = BudgetLeaseState::cancelled;
            slot->reservation.release();
            return true;
        }
        return false;
    }

    void release_slot(const std::shared_ptr<LeaseSlot>& slot) noexcept {
        if (!slot) {
            return;
        }
        std::lock_guard<std::mutex> lock(mu);
        if (slot->state != BudgetLeaseState::active) {
            return;
        }
        slot->state = BudgetLeaseState::released;
        slot->reservation.release();
        active_slots.erase(slot->id);
    }

    bool cancel_slot(const std::shared_ptr<LeaseSlot>& slot) noexcept {
        if (!slot) {
            return false;
        }
        std::lock_guard<std::mutex> lock(mu);
        if (slot->state != BudgetLeaseState::active) {
            return false;
        }
        slot->state = BudgetLeaseState::cancelled;
        slot->reservation.release();
        active_slots.erase(slot->id);
        return true;
    }
};

struct CancelState {
    struct Watcher {
        std::weak_ptr<CoordinatorState> coordinator;
        std::weak_ptr<LeaseSlot> slot;
        std::uint64_t lease_id = 0;
    };

    std::atomic<bool> cancelled{false};
    std::mutex mu;
    std::vector<Watcher> watchers;
    std::size_t prune_threshold = 64;

    bool attach(const std::shared_ptr<CoordinatorState>& coordinator,
                const std::shared_ptr<LeaseSlot>& slot) {
        std::lock_guard<std::mutex> lock(mu);
        if (cancelled.load(std::memory_order_acquire)) {
            return false;
        }
        if (watchers.size() >= prune_threshold) {
            watchers.erase(
                std::remove_if(watchers.begin(), watchers.end(),
                               [](const Watcher& w) { return w.slot.expired(); }),
                watchers.end());
            prune_threshold = std::max<std::size_t>(64, watchers.size() * 2);
        }
        watchers.push_back(Watcher{coordinator, slot, slot->id});
        return true;
    }

    void trigger() noexcept {
        std::vector<Watcher> pending;
        {
            std::lock_guard<std::mutex> lock(mu);
            cancelled.store(true, std::memory_order_release);
            pending.swap(watchers);
        }
        for (const auto& w : pending) {
            if (auto coord = w.coordinator.lock()) {
                if (!w.slot.expired()) {
                    coord->cancel_by_id(w.lease_id);
                }
            }
        }
    }
};

} // namespace detail

CancelToken::CancelToken(std::shared_ptr<detail::CancelState> state) noexcept
    : state_(std::move(state)) {}

bool CancelToken::is_cancelled() const noexcept {
    return state_ && state_->cancelled.load(std::memory_order_acquire);
}

CancelSource::CancelSource()
    : state_(std::make_shared<detail::CancelState>()) {}

void CancelSource::cancel() noexcept {
    if (state_) {
        state_->trigger();
    }
}

bool CancelSource::is_cancelled() const noexcept {
    return state_ && state_->cancelled.load(std::memory_order_acquire);
}

ResolvedCompileDevice resolve_compile_device_resource(
    const ::cx::CompileDeviceSelection& selection,
    int default_cuda_device) {
    const std::string device = normalize_ascii(selection.device);
    if (!device.empty()) {
        return parse_explicit_device(device, default_cuda_device);
    }

    if (const auto from_backend =
            try_parse_backend_hint(selection.backend, default_cuda_device)) {
        return *from_backend;
    }

    const std::string backend = normalize_ascii(selection.backend);
    const std::string family = normalize_ascii(selection.family);
    if (family == "cpu" || family == "host") {
        return {true, false, BudgetResource::cpu(), {}};
    }
    if (family == "cuda" || family == "gpu") {
        if (default_cuda_device < 0) {
            return {false, true, BudgetResource::cpu(),
                    "negative CUDA device index"};
        }
        return {true, true, BudgetResource::cuda(default_cuda_device), {}};
    }

    const std::string requested = normalize_ascii(selection.requested);
    if (!requested.empty()) {
        if (requested == "auto" || requested == "none") {
            return {true, false, BudgetResource::cpu(), {}};
        }
        return parse_explicit_device(requested, default_cuda_device);
    }

    if (!backend.empty() || !family.empty()) {
        return {false, false, BudgetResource::cpu(),
                "unsupported compile device selection"};
    }

    return {true, false, BudgetResource::cpu(), {}};
}

BudgetLease::BudgetLease(std::shared_ptr<detail::CoordinatorState> state,
                         std::shared_ptr<detail::LeaseSlot> slot) noexcept
    : state_(std::move(state)), slot_(std::move(slot)) {}

BudgetLease::~BudgetLease() {
    release();
}

BudgetLease::BudgetLease(BudgetLease&& other) noexcept
    : state_(std::move(other.state_)), slot_(std::move(other.slot_)) {}

BudgetLease& BudgetLease::operator=(BudgetLease&& other) noexcept {
    if (this != &other) {
        release();
        state_ = std::move(other.state_);
        slot_ = std::move(other.slot_);
    }
    return *this;
}

std::uint64_t BudgetLease::id() const noexcept {
    return slot_ ? slot_->id : 0;
}

bool BudgetLease::active() const {
    return state() == BudgetLeaseState::active;
}

bool BudgetLease::released() const {
    return state() == BudgetLeaseState::released;
}

bool BudgetLease::cancelled() const {
    return state() == BudgetLeaseState::cancelled;
}

BudgetLeaseState BudgetLease::state() const {
    if (!state_ || !slot_) {
        return BudgetLeaseState::empty;
    }
    std::lock_guard<std::mutex> lock(state_->mu);
    return slot_->state;
}

BudgetLeaseOwner BudgetLease::owner() const noexcept {
    return slot_ ? slot_->owner : BudgetLeaseOwner::tensor;
}

std::size_t BudgetLease::size() const {
    if (!state_ || !slot_) {
        return 0;
    }
    std::lock_guard<std::mutex> lock(state_->mu);
    if (slot_->state != BudgetLeaseState::active) {
        return 0;
    }
    return slot_->reservation.size();
}

std::size_t BudgetLease::requested_bytes() const noexcept {
    return slot_ ? slot_->requested_bytes : 0;
}

std::optional<BudgetResource> BudgetLease::resource() const noexcept {
    if (!slot_) {
        return std::nullopt;
    }
    return slot_->granted_resource;
}

std::optional<BudgetResource> BudgetLease::requested_resource() const noexcept {
    if (!slot_) {
        return std::nullopt;
    }
    return slot_->requested_resource;
}

std::string BudgetLease::label() const {
    return slot_ ? slot_->label : std::string{};
}

bool BudgetLease::cancellation_requested() const noexcept {
    return slot_ && slot_->cancel_token.is_cancelled();
}

void BudgetLease::release() noexcept {
    if (state_ && slot_) {
        state_->release_slot(slot_);
    }
}

bool BudgetLease::cancel() noexcept {
    if (!state_ || !slot_) {
        return false;
    }
    return state_->cancel_slot(slot_);
}

CompileDeviceBudgetCoordinator::CompileDeviceBudgetCoordinator(
    DeviceBudget cpu_budget,
    std::vector<DeviceBudget> cuda_budgets) {
    if (cpu_budget.resource() != BudgetResource::cpu()) {
        throw std::invalid_argument(
            "CompileDeviceBudgetCoordinator requires a CPU DeviceBudget");
    }

    std::unordered_map<int, DeviceBudget> cuda_map;
    std::vector<int> cuda_order;
    cuda_order.reserve(cuda_budgets.size());

    for (auto& budget : cuda_budgets) {
        const BudgetResource res = budget.resource();
        if (res.kind != BudgetResourceKind::cuda || res.device < 0) {
            throw std::invalid_argument(
                "CompileDeviceBudgetCoordinator CUDA budgets require valid CUDA device labels");
        }
        auto [it, inserted] = cuda_map.emplace(res.device, budget);
        if (!inserted) {
            throw std::invalid_argument(
                "CompileDeviceBudgetCoordinator duplicate CUDA device budget");
        }
        cuda_order.push_back(res.device);
    }

    std::sort(cuda_order.begin(), cuda_order.end());
    state_ = std::make_shared<detail::CoordinatorState>(
        std::move(cpu_budget), std::move(cuda_map), std::move(cuda_order));
}

CompileDeviceBudgetCoordinator CompileDeviceBudgetCoordinator::create(
    std::size_t cpu_limit,
    std::vector<std::pair<int, std::size_t>> cuda_limits) {
    DeviceBudget cpu_budget(cpu_limit, BudgetResource::cpu());
    std::vector<DeviceBudget> cuda_budgets;
    cuda_budgets.reserve(cuda_limits.size());
    for (const auto& [device, limit] : cuda_limits) {
        cuda_budgets.emplace_back(limit, BudgetResource::cuda(device));
    }
    return CompileDeviceBudgetCoordinator(
        std::move(cpu_budget), std::move(cuda_budgets));
}

BudgetAcquireResult CompileDeviceBudgetCoordinator::reserve_internal(
    BudgetLeaseOwner owner,
    BudgetResource requested_resource,
    std::size_t bytes,
    std::string label,
    bool allow_cpu_fallback,
    CancelToken cancel_token) {
    BudgetAcquireResult result;
    result.requested_resource = requested_resource;
    result.requested_bytes = bytes;

    if (!state_) {
        result.status = BudgetAcquireStatus::denied_invalid_request;
        result.reason = "budget coordinator is not initialized";
        return result;
    }

    if (cancel_token.is_cancelled()) {
        result.status = BudgetAcquireStatus::cancelled;
        result.reason = "budget request cancelled before reservation";
        return result;
    }

    if (!is_valid_resource_label(requested_resource)) {
        result.status = BudgetAcquireStatus::denied_invalid_request;
        result.reason = "invalid budget resource label";
        return result;
    }

    std::shared_ptr<detail::LeaseSlot> slot;
    {
        std::lock_guard<std::mutex> lock(state_->mu);
        if (cancel_token.is_cancelled()) {
            result.status = BudgetAcquireStatus::cancelled;
            result.reason = "budget request cancelled before reservation";
            return result;
        }

        const auto primary_budget =
            state_->find_budget_unlocked(requested_resource);
        std::optional<BudgetReservation> reservation;
        BudgetResource granted_resource = requested_resource;
        BudgetAcquireStatus success_status = BudgetAcquireStatus::acquired;

        if (primary_budget.has_value()) {
            reservation = primary_budget->reserve(bytes);
        }

        if (!reservation.has_value()) {
            const bool can_fallback =
                allow_cpu_fallback &&
                requested_resource.kind == BudgetResourceKind::cuda;
            if (can_fallback) {
                reservation = state_->cpu_budget.reserve(bytes);
                if (reservation.has_value()) {
                    granted_resource = BudgetResource::cpu();
                    success_status = BudgetAcquireStatus::fell_back_to_cpu;
                } else {
                    result.status = BudgetAcquireStatus::denied_capacity;
                    result.reason = primary_budget.has_value()
                        ? "insufficient CUDA and CPU fallback budget capacity"
                        : "CUDA resource unavailable and insufficient CPU fallback budget capacity";
                    return result;
                }
            } else {
                if (!primary_budget.has_value()) {
                    result.status =
                        BudgetAcquireStatus::denied_unavailable_resource;
                    result.reason = "requested device resource is not registered";
                } else {
                    result.status = BudgetAcquireStatus::denied_capacity;
                    result.reason = "insufficient device budget capacity";
                }
                return result;
            }
        }

        const std::uint64_t id = state_->next_id++;
        slot = std::make_shared<detail::LeaseSlot>();
        slot->id = id;
        slot->owner = owner;
        slot->requested_resource = requested_resource;
        slot->granted_resource = granted_resource;
        slot->requested_bytes = bytes;
        slot->label = std::move(label);
        slot->cancel_token = cancel_token;
        slot->state = BudgetLeaseState::active;
        slot->reservation = std::move(*reservation);
        state_->active_slots.emplace(id, slot);

        result.status = success_status;
        result.granted_resource = granted_resource;
        result.reason = (success_status == BudgetAcquireStatus::fell_back_to_cpu)
            ? "fell back to CPU budget"
            : "reserved on requested resource";
    }

    if (cancel_token.state_ && !cancel_token.state_->attach(state_, slot)) {
        state_->cancel_by_id(slot->id);
        result.status = BudgetAcquireStatus::cancelled;
        result.granted_resource.reset();
        result.lease.reset();
        result.reason = "budget request cancelled";
        return result;
    }

    result.lease.emplace(BudgetLease(state_, std::move(slot)));
    return result;
}

BudgetAcquireResult CompileDeviceBudgetCoordinator::reserve_tensor(
    const TensorBudgetRequest& request) {
    return reserve_internal(
        BudgetLeaseOwner::tensor,
        request.resource,
        request.bytes,
        request.label,
        request.allow_cpu_fallback,
        request.cancel_token);
}

BudgetAcquireResult CompileDeviceBudgetCoordinator::reserve_tensor(
    std::size_t bytes,
    BudgetResource resource,
    bool allow_cpu_fallback,
    std::string label,
    CancelToken cancel_token) {
    return reserve_internal(
        BudgetLeaseOwner::tensor,
        resource,
        bytes,
        std::move(label),
        allow_cpu_fallback,
        std::move(cancel_token));
}

BudgetAcquireResult CompileDeviceBudgetCoordinator::reserve_compile_stage(
    const CompileStageBudgetRequest& request) {
    if (request.cancel_token.is_cancelled()) {
        BudgetAcquireResult result;
        result.status = BudgetAcquireStatus::cancelled;
        result.requested_bytes = request.bytes;
        result.reason = "compile stage budget request cancelled";
        return result;
    }

    const ResolvedCompileDevice resolved = resolve_compile_device_resource(
        request.selection, request.preferred_cuda_device);
    if (!resolved.valid) {
        BudgetAcquireResult result;
        result.status = BudgetAcquireStatus::denied_invalid_request;
        result.requested_bytes = request.bytes;
        result.reason = resolved.reason;
        return result;
    }

    return reserve_internal(
        BudgetLeaseOwner::compile_stage,
        resolved.resource,
        request.bytes,
        request.stage_name,
        request.allow_cpu_fallback,
        request.cancel_token);
}

bool CompileDeviceBudgetCoordinator::cancel(std::uint64_t lease_id) noexcept {
    if (!state_) {
        return false;
    }
    return state_->cancel_by_id(lease_id);
}

std::size_t CompileDeviceBudgetCoordinator::cancel_owner(
    BudgetLeaseOwner owner) noexcept {
    if (!state_) {
        return 0;
    }
    std::lock_guard<std::mutex> lock(state_->mu);
    std::size_t count = 0;
    for (auto it = state_->active_slots.begin(); it != state_->active_slots.end();) {
        if (it->second->owner == owner) {
            if (it->second->state == BudgetLeaseState::active) {
                it->second->state = BudgetLeaseState::cancelled;
                it->second->reservation.release();
                ++count;
            }
            it = state_->active_slots.erase(it);
        } else {
            ++it;
        }
    }
    return count;
}

std::size_t CompileDeviceBudgetCoordinator::cancel_all() noexcept {
    if (!state_) {
        return 0;
    }
    std::lock_guard<std::mutex> lock(state_->mu);
    std::size_t count = 0;
    for (auto& [id, slot] : state_->active_slots) {
        (void)id;
        if (slot->state == BudgetLeaseState::active) {
            slot->state = BudgetLeaseState::cancelled;
            slot->reservation.release();
            ++count;
        }
    }
    state_->active_slots.clear();
    return count;
}

bool CompileDeviceBudgetCoordinator::has_resource(BudgetResource resource) const {
    return budget_for(resource).has_value();
}

std::optional<DeviceBudget> CompileDeviceBudgetCoordinator::budget_for(
    BudgetResource resource) const {
    if (!state_) {
        return std::nullopt;
    }
    return state_->find_budget_unlocked(resource);
}

std::vector<BudgetResource> CompileDeviceBudgetCoordinator::resources() const {
    if (!state_) {
        return {};
    }
    std::vector<BudgetResource> out;
    out.reserve(1 + state_->cuda_device_order.size());
    out.push_back(BudgetResource::cpu());
    for (int device : state_->cuda_device_order) {
        out.push_back(BudgetResource::cuda(device));
    }
    return out;
}

std::optional<std::size_t> CompileDeviceBudgetCoordinator::limit(
    BudgetResource resource) const {
    const auto budget = budget_for(resource);
    if (!budget.has_value()) {
        return std::nullopt;
    }
    return budget->limit();
}

std::optional<std::size_t> CompileDeviceBudgetCoordinator::used(
    BudgetResource resource) const {
    const auto budget = budget_for(resource);
    if (!budget.has_value()) {
        return std::nullopt;
    }
    return budget->used();
}

std::optional<std::size_t> CompileDeviceBudgetCoordinator::available(
    BudgetResource resource) const {
    const auto budget = budget_for(resource);
    if (!budget.has_value()) {
        return std::nullopt;
    }
    return budget->available();
}

std::size_t CompileDeviceBudgetCoordinator::active_lease_count() const {
    if (!state_) {
        return 0;
    }
    std::lock_guard<std::mutex> lock(state_->mu);
    return state_->active_slots.size();
}

std::size_t CompileDeviceBudgetCoordinator::active_lease_count(
    BudgetLeaseOwner owner) const {
    if (!state_) {
        return 0;
    }
    std::lock_guard<std::mutex> lock(state_->mu);
    std::size_t count = 0;
    for (const auto& [id, slot] : state_->active_slots) {
        (void)id;
        if (slot->owner == owner && slot->state == BudgetLeaseState::active) {
            ++count;
        }
    }
    return count;
}

std::size_t CompileDeviceBudgetCoordinator::active_bytes(
    BudgetLeaseOwner owner,
    BudgetResource resource) const {
    if (!state_) {
        return 0;
    }
    std::lock_guard<std::mutex> lock(state_->mu);
    std::size_t total = 0;
    for (const auto& [id, slot] : state_->active_slots) {
        (void)id;
        if (slot->owner == owner &&
            slot->state == BudgetLeaseState::active &&
            slot->granted_resource == resource) {
            total += slot->reservation.size();
        }
    }
    return total;
}

std::vector<BudgetLeaseInfo> CompileDeviceBudgetCoordinator::active_leases() const {
    if (!state_) {
        return {};
    }
    std::lock_guard<std::mutex> lock(state_->mu);
    std::vector<BudgetLeaseInfo> out;
    out.reserve(state_->active_slots.size());
    for (const auto& [id, slot] : state_->active_slots) {
        (void)id;
        out.push_back(BudgetLeaseInfo{
            slot->id,
            slot->owner,
            slot->state,
            slot->requested_resource,
            slot->granted_resource,
            slot->requested_bytes,
            slot->reservation.size(),
            slot->label,
        });
    }
    std::sort(out.begin(), out.end(),
              [](const BudgetLeaseInfo& a, const BudgetLeaseInfo& b) {
                  return a.id < b.id;
              });
    return out;
}

} // namespace cx::tensor
