// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/ipc/local_service.hpp>
#include <memory>
#include <optional>
#include <stop_token>

namespace cx::ipc {

// A lease reserves one connection slot. The shared state survives the pool
// when a lease outlives it. Closing the pool prevents further acquisitions.
class ServiceLeasePool {
    struct State;
    std::shared_ptr<State> state_;

public:
    class Lease {
        friend class ServiceLeasePool;
        std::shared_ptr<State> state_;
        explicit Lease(std::shared_ptr<State> state) noexcept;
    public:
        Lease() noexcept = default;
        ~Lease();
        Lease(Lease&& other) noexcept;
        Lease& operator=(Lease&& other) noexcept;
        Lease(const Lease&) = delete;
        Lease& operator=(const Lease&) = delete;
        void release() noexcept;
        [[nodiscard]] explicit operator bool() const noexcept;
    };

    explicit ServiceLeasePool(std::size_t capacity);
    ~ServiceLeasePool();
    ServiceLeasePool(const ServiceLeasePool&) = delete;
    ServiceLeasePool& operator=(const ServiceLeasePool&) = delete;

    [[nodiscard]] std::optional<Lease> try_acquire();
    void close() noexcept;
    [[nodiscard]] std::size_t in_flight() const;
    [[nodiscard]] bool wait_until_idle(ServiceClock::time_point deadline) const;
};

// Owns the listener and its service thread. The handler runs on an owned
// executor with up to max_in_flight concurrent handlers. Handlers must
// honor the stop token and deadline and must not retain the connection.
// The caller must supply a listener created with same_user enabled.
class ServiceLifecycleContext {
    struct Impl;
    std::unique_ptr<Impl> impl_;

public:
    ServiceLifecycleContext(Listener listener, ConnectionHandler handler,
                            LocalServiceOptions options = {});
    ~ServiceLifecycleContext();
    ServiceLifecycleContext(const ServiceLifecycleContext&) = delete;
    ServiceLifecycleContext& operator=(const ServiceLifecycleContext&) = delete;

    // Stops admission and requests cooperative cancellation of handlers.
    void request_stop() noexcept;
    [[nodiscard]] std::stop_token stop_token() const noexcept;

    // Joins the service and all handlers. Call from the owning thread only,
    // never from a handler. Repeated calls return the same report.
    [[nodiscard]] LocalServiceReport wait();
};

} // namespace cx::ipc
