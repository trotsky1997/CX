// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/api/worker_endpoint.hpp>

#include <cstddef>
#include <map>
#include <mutex>
#include <optional>
#include <vector>

namespace cx::api {

// Thread-safe registry of worker endpoints that are already bound locally.
// Publishing an endpoint never performs network or IO operations.
class WorkerEndpointPool {
public:
    // Inserts or replaces an index's endpoint. Returns false if the endpoint
    // is not a nonzero-port IPv4 or IPv6 loopback endpoint.
    [[nodiscard]] bool publish(std::size_t index, const net::Endpoint& endpoint);

    // Removes an index. Returns true only when an endpoint was present.
    [[nodiscard]] bool unpublish(std::size_t index);

    // Returns a stable index-ordered snapshot of all published endpoints.
    [[nodiscard]] std::vector<WorkerBoundEndpoint> ready_endpoints() const;

    // Acquires the next endpoint in ascending index order, wrapping at the end.
    // Removed indices are skipped. Returns empty when no endpoint is published.
    [[nodiscard]] std::optional<WorkerBoundEndpoint> acquire_next();

private:
    mutable std::mutex mutex_;
    std::map<std::size_t, net::Endpoint> endpoints_;
    std::optional<std::size_t> last_acquired_index_;
};

} // namespace cx::api
