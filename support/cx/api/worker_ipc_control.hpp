// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/api/worker_plan.hpp>
#include <cx/ipc/named_event.hpp>
#include <cx/ipc/shared_memory.hpp>
#include <cx/net/endpoint.hpp>
#include <optional>

#include <chrono>
#include <cstddef>
#include <stop_token>
#include <string_view>
#include <vector>

namespace cx::api {

// Prefixes contain 1..48 ASCII letters, digits, underscores or hyphens.
// The caller must choose a unique prefix for each concurrently active group.
inline constexpr const char* worker_control_prefix_environment = "CX_API_WORKER_CONTROL_PREFIX";

// Owns one manual-reset readiness event per worker and one group stop event.
// Destruction closes the owner's events. Move only when no calls are in flight.
class WorkerControlOwner {
    std::vector<ipc::NamedEvent> ready_;
    std::vector<ipc::SharedMemory> endpoints_;
    ipc::NamedEvent stop_;

    WorkerControlOwner(std::vector<ipc::NamedEvent> ready, std::vector<ipc::SharedMemory> endpoints, ipc::NamedEvent stop);
public:
    WorkerControlOwner() = default;
    WorkerControlOwner(WorkerControlOwner&&) noexcept = default;
    WorkerControlOwner& operator=(WorkerControlOwner&&) noexcept = default;
    WorkerControlOwner(const WorkerControlOwner&) = delete;
    WorkerControlOwner& operator=(const WorkerControlOwner&) = delete;

    [[nodiscard]] static ipc::Result<WorkerControlOwner>
    create(std::string_view prefix, std::size_t worker_count);

    // False denotes timeout. Cancellation and IPC failures are errors.
    [[nodiscard]] ipc::Result<bool>
    wait_ready(std::size_t index, std::chrono::milliseconds timeout,
               std::stop_token stop = {});
    // An endpoint becomes visible after the corresponding readiness event.
    [[nodiscard]] ipc::Result<std::optional<net::Endpoint>> ready_endpoint(std::size_t index);
    [[nodiscard]] ipc::Result<void> request_stop();
};

// A worker opens the events created by its owner. Readiness and stop remain
// signalled for the lifetime of the group once marked.
class WorkerControlPeer {
    ipc::NamedEvent ready_;
    ipc::SharedMemory endpoint_;
    ipc::NamedEvent stop_;
    bool marked_ = false;

    WorkerControlPeer(ipc::NamedEvent ready, ipc::SharedMemory endpoint, ipc::NamedEvent stop);
public:
    WorkerControlPeer() = default;
    WorkerControlPeer(WorkerControlPeer&&) noexcept = default;
    WorkerControlPeer& operator=(WorkerControlPeer&&) noexcept = default;
    WorkerControlPeer(const WorkerControlPeer&) = delete;
    WorkerControlPeer& operator=(const WorkerControlPeer&) = delete;

    [[nodiscard]] static ipc::Result<WorkerControlPeer>
    open(std::string_view prefix, std::size_t index);
    [[nodiscard]] ipc::Result<void> mark_ready();
    [[nodiscard]] ipc::Result<void> mark_ready(const net::Endpoint& endpoint);
    [[nodiscard]] ipc::Result<bool>
    wait_for_stop(std::chrono::milliseconds timeout, std::stop_token stop = {});
};

} // namespace cx::api
