// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "capnp_service_session.hpp"
#include "capnp_service_router.hpp"
#include "service_lifecycle_context.hpp"
namespace cx::ipc {
struct LocalCapnpServiceOptions {
    LocalServiceOptions service{};
    SessionOptions session{};
    std::size_t max_requests_per_connection=32;
};
// Owns only explicitly registered application capabilities. The supplied
// listener is local/same-user; one worker serializes all registry dispatches.
class LocalCapnpService {
    struct State;
    std::unique_ptr<State> state_;
    std::unique_ptr<ServiceLifecycleContext> running_;
public:
    explicit LocalCapnpService(std::size_t capacity=128);
    ~LocalCapnpService();
    LocalCapnpService(const LocalCapnpService&)=delete;
    LocalCapnpService& operator=(const LocalCapnpService&)=delete;
    Result<void> add(std::string service,std::string method,CapnpMethodId,
                     std::shared_ptr<capnp_rpc::Capability>);
    std::optional<CapnpMethodId> lookup(std::string_view service,std::string_view method)const;
    Result<void> start(Listener,LocalCapnpServiceOptions={});
    void stop() noexcept;
    LocalServiceReport wait();
};
}
