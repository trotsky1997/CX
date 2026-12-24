// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/model/capnp_capabilities.hpp>

#include <cstddef>
#include <cstdint>
#include <exception>
#include <memory>
#include <stop_token>
#include <utility>

namespace cx::model::capnp::rpc {

// Synchronous in-process dispatch. The table must outlive this dispatcher.
class LocalDispatcher {
public:
    struct Limits {
        std::size_t max_request_bytes = 64 * 1024 * 1024;
        std::size_t max_response_bytes = 64 * 1024 * 1024;
    };

private:
    CapabilityTable& table_;
    Limits limits_;

    static Error error(ErrorCode code, const char* message) {
        return Error{code, message};
    }

public:
    explicit LocalDispatcher(CapabilityTable& table) : LocalDispatcher(table, Limits{}) {}
    LocalDispatcher(CapabilityTable& table, Limits limits)
        : table_(table), limits_(limits) {}

    std::expected<cx::Buffer, Error> dispatch(
        CapabilityId id, std::uint64_t interface_id, std::uint16_t method_id,
        cx::Bytes request, std::stop_token stop = {}) const {
        if (request.size() > limits_.max_request_bytes)
            return std::unexpected(error(ErrorCode::limit, "Request exceeds local dispatch limit"));
        if (stop.stop_requested())
            return std::unexpected(error(ErrorCode::cancelled, "Call cancelled before execution"));

        std::shared_ptr<Capability> capability;
        try {
            auto resolved = table_.resolve(id);
            if (!resolved) return std::unexpected(resolved.error());
            capability = std::move(*resolved);
            if (!capability)
                return std::unexpected(error(ErrorCode::invalid_capability, "Resolved capability is empty"));

            // Keep the complete method identity intact at the application boundary.
            auto response = capability->call(interface_id, method_id, request, stop);
            if (!response) return std::unexpected(response.error());
            if (stop.stop_requested())
                return std::unexpected(error(ErrorCode::cancelled, "Call cancelled before response publication"));
            if (response->size() > limits_.max_response_bytes)
                return std::unexpected(error(ErrorCode::limit, "Response exceeds local dispatch limit"));
            return std::move(*response);
        } catch (const std::exception& e) {
            return std::unexpected(error(ErrorCode::failed, e.what()));
        } catch (...) {
            return std::unexpected(error(ErrorCode::failed, "Capability threw a non-standard exception"));
        }
    }
};

} // namespace cx::model::capnp::rpc
