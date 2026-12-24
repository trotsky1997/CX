// SPDX-License-Identifier: Apache-2.0
#include <cx/api/worker_endpoint_pool.hpp>

namespace cx::api {
bool WorkerEndpointPool::publish(std::size_t index, const net::Endpoint& endpoint) {
    if (!is_bound_worker_endpoint(endpoint)) return false;
    std::lock_guard lock(mutex_);
    endpoints_.insert_or_assign(index, endpoint);
    return true;
}

bool WorkerEndpointPool::unpublish(std::size_t index) {
    std::lock_guard lock(mutex_);
    return endpoints_.erase(index) != 0;
}

std::vector<WorkerBoundEndpoint> WorkerEndpointPool::ready_endpoints() const {
    std::lock_guard lock(mutex_);
    std::vector<WorkerBoundEndpoint> result;
    result.reserve(endpoints_.size());
    for (const auto& [index, endpoint] : endpoints_) {
        result.push_back({index, endpoint});
    }
    return result;
}

std::optional<WorkerBoundEndpoint> WorkerEndpointPool::acquire_next() {
    std::lock_guard lock(mutex_);
    if (endpoints_.empty()) return std::nullopt;

    auto selected = endpoints_.begin();
    if (last_acquired_index_) {
        selected = endpoints_.upper_bound(*last_acquired_index_);
        if (selected == endpoints_.end()) selected = endpoints_.begin();
    }
    last_acquired_index_ = selected->first;
    return WorkerBoundEndpoint{selected->first, selected->second};
}

} // namespace cx::api
