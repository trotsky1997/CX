#pragma once
#include <cx/ipc/capnp_service_session.hpp>
#include <cx/ipc/request_multiplexer.hpp>
#include <map>
namespace cx::ipc {
// Single-owner local session. The caller drives pump and consumes results.
class CapnpMultiplexer {
public:
    explicit CapnpMultiplexer(RequestMultiplexer& transport,SessionOptions options={})
        : transport_(transport),options_(options) {}
    SessionResult<std::uint64_t> submit(CapnpMethodId,::cx::Bytes,std::stop_token={});
    SessionResult<std::optional<RequestMultiplexer::Event>> pump(std::stop_token={});
    SessionResult<std::optional<RequestMultiplexer::Event>> pump_for(std::chrono::milliseconds,std::stop_token={});
    SessionResult<std::optional<::cx::Buffer>> take(std::uint64_t);
    SessionResult<void> cancel(std::uint64_t,std::stop_token={});
    SessionResult<void> cancel_for(std::uint64_t,std::chrono::milliseconds,std::stop_token={});
    bool open() const noexcept { return transport_.open(); }
    void close() noexcept;
private:
    RequestMultiplexer& transport_;
    SessionOptions options_;
    std::map<std::uint64_t,CapnpMethodId> pending_;
};
}
