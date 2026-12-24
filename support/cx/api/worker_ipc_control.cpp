// SPDX-License-Identifier: Apache-2.0
#include <cx/api/worker_ipc_control.hpp>
#include <cx/api/worker_endpoint.hpp>
#include <algorithm>

#include <expected>
#include <string>
#include <utility>

namespace cx::api {
namespace {

bool valid_prefix(std::string_view prefix) noexcept {
    if (prefix.empty() || prefix.size() > 48) return false;
    for (char c : prefix) {
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_' || c == '-')) return false;
    }
    return true;
}

ipc::Error invalid(std::string operation, std::string message) {
    return {ipc::ErrorCode::invalid_endpoint, std::move(operation), std::move(message)};
}

std::string ready_name(std::string_view prefix, std::size_t index) {
    return std::string(prefix) + "_ready_" + std::to_string(index);
}

std::string endpoint_name(std::string_view prefix, std::size_t index) {
    return std::string(prefix) + "_endpoint_" + std::to_string(index);
}

std::string stop_name(std::string_view prefix) {
    return std::string(prefix) + "_stop";
}

} // namespace

WorkerControlOwner::WorkerControlOwner(std::vector<ipc::NamedEvent> ready,
                                       std::vector<ipc::SharedMemory> endpoints, ipc::NamedEvent stop)
    : ready_(std::move(ready)), endpoints_(std::move(endpoints)), stop_(std::move(stop)) {}

ipc::Result<WorkerControlOwner>
WorkerControlOwner::create(std::string_view prefix, std::size_t worker_count) {
    if (!valid_prefix(prefix)) {
        return std::unexpected(invalid("worker_control.create", "Invalid worker control prefix"));
    }
    if (worker_count == 0 || worker_count > max_worker_control_workers) {
        return std::unexpected(ipc::Error{ipc::ErrorCode::limit, "worker_control.create",
            "Worker count must be between 1 and " + std::to_string(max_worker_control_workers)});
    }

    auto stop = ipc::NamedEvent::create(stop_name(prefix), ipc::EventReset::manual);
    if (!stop) return std::unexpected(stop.error());

    // Local owners close all successfully created events if a later create fails.
    std::vector<ipc::NamedEvent> ready;
    ready.reserve(worker_count);
    std::vector<ipc::SharedMemory> endpoints;
    endpoints.reserve(worker_count);
    for (std::size_t i = 0; i < worker_count; ++i) {
        auto event = ipc::NamedEvent::create(ready_name(prefix, i), ipc::EventReset::manual);
        if (!event) return std::unexpected(event.error());
        ready.push_back(std::move(*event));
        auto mapping = ipc::SharedMemory::create(endpoint_name(prefix, i), worker_endpoint_wire_size, {worker_endpoint_wire_size});
        if (!mapping) return std::unexpected(mapping.error());
        endpoints.push_back(std::move(*mapping));
    }
    return WorkerControlOwner(std::move(ready), std::move(endpoints), std::move(*stop));
}

ipc::Result<bool> WorkerControlOwner::wait_ready(std::size_t index,
                                                 std::chrono::milliseconds timeout,
                                                 std::stop_token stop) {
    if (index >= ready_.size()) {
        return std::unexpected(invalid("worker_control.wait_ready", "Worker index is outside this group"));
    }
    return ready_[index].wait_for(timeout, stop);
}

ipc::Result<std::optional<net::Endpoint>> WorkerControlOwner::ready_endpoint(std::size_t index) {
    auto ready = wait_ready(index, std::chrono::milliseconds(0));
    if (!ready) return std::unexpected(ready.error());
    if (!*ready) return std::optional<net::Endpoint>{};
    return decode_worker_endpoint(endpoints_[index].bytes());
}

ipc::Result<void> WorkerControlOwner::request_stop() {
    return stop_.signal();
}

WorkerControlPeer::WorkerControlPeer(ipc::NamedEvent ready, ipc::SharedMemory endpoint, ipc::NamedEvent stop)
    : ready_(std::move(ready)), endpoint_(std::move(endpoint)), stop_(std::move(stop)) {}

ipc::Result<WorkerControlPeer>
WorkerControlPeer::open(std::string_view prefix, std::size_t index) {
    if (!valid_prefix(prefix)) {
        return std::unexpected(invalid("worker_control.open", "Invalid worker control prefix"));
    }
    if (index >= max_worker_control_workers) {
        return std::unexpected(ipc::Error{ipc::ErrorCode::limit, "worker_control.open",
                                          "Worker index exceeds the supported limit"});
    }
    auto ready = ipc::NamedEvent::open(ready_name(prefix, index), ipc::EventReset::manual);
    if (!ready) return std::unexpected(ready.error());
    auto stop = ipc::NamedEvent::open(stop_name(prefix), ipc::EventReset::manual);
    if (!stop) return std::unexpected(stop.error());
    auto mapping = ipc::SharedMemory::open(endpoint_name(prefix, index), worker_endpoint_wire_size,
        ipc::MappingAccess::read_write, {worker_endpoint_wire_size});
    if (!mapping) return std::unexpected(mapping.error());
    return WorkerControlPeer(std::move(*ready), std::move(*mapping), std::move(*stop));
}

ipc::Result<void> WorkerControlPeer::mark_ready() {
    auto result = ready_.signal();
    if (result) marked_ = true;
    return result;
}

ipc::Result<void> WorkerControlPeer::mark_ready(const net::Endpoint& endpoint) {
    if (marked_) return std::unexpected(ipc::Error{ipc::ErrorCode::already_exists,
        "worker_control.mark_ready", "Worker endpoint was already published"});
    auto wire = encode_worker_endpoint(endpoint);
    if (!wire) return std::unexpected(wire.error());
    auto mapping = endpoint_.writable_bytes();
    if (!mapping) return std::unexpected(mapping.error());
    std::copy(wire->begin(), wire->end(), mapping->begin());
    return mark_ready();
}

ipc::Result<bool> WorkerControlPeer::wait_for_stop(std::chrono::milliseconds timeout,
                                                 std::stop_token stop) {
    return stop_.wait_for(timeout, stop);
}

} // namespace cx::api
