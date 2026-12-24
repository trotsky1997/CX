// SPDX-License-Identifier: Apache-2.0
#include "capnp_client.hpp"
#include <algorithm>
#include <chrono>
#include <utility>

namespace cx::ipc {
namespace {
using Clock = std::chrono::steady_clock;
using Ms = std::chrono::milliseconds;
template<class T> SessionResult<T> closed() {
    return std::unexpected(SessionError{Error{ErrorCode::closed,"capnp-client","local Capnp client is closed"}});
}
template<class T> SessionResult<T> fault(SessionFault code,CapnpMethodId method={}) {
    return std::unexpected(SessionError{SessionDiagnostic{code,method}});
}
bool transient(const SessionError& error) {
    const auto* transport=std::get_if<Error>(&error);
    return transport&&(transport->code==ErrorCode::timeout||transport->code==ErrorCode::interrupted);
}
}
struct CapnpClient::Impl {
    RequestMultiplexer transport;
    CapnpMultiplexer multiplex;
    CapnpPendingCallGroup calls;
    SessionOptions options;
    Impl(MessageStream stream,CapnpClientOptions limits)
        :transport(std::move(stream),limits.requests),multiplex(transport,limits.session),
         calls(multiplex,limits.requests.max_pending,limits.requests.max_response_bytes),options(limits.session){}
};
CapnpClient::CapnpClient(std::unique_ptr<Impl> impl):impl_(std::move(impl)){}
CapnpClient::~CapnpClient()=default;
CapnpClient::CapnpClient(CapnpClient&&) noexcept=default;
CapnpClient& CapnpClient::operator=(CapnpClient&&) noexcept=default;
SessionResult<CapnpClient> CapnpClient::from_stream(MessageStream stream,CapnpClientOptions options) {
    if(!stream.open())return closed<CapnpClient>();
    if(options.session.timeout<=Ms{0}||options.session.timeout>Ms{300000})
        return fault<CapnpClient>(SessionFault::invalid_timeout);
    if(!options.requests.max_pending||!options.requests.max_request_bytes||!options.requests.max_response_bytes||
        options.session.frames.max_payload<capnp_session_header_bytes||!options.session.frames.max_frames_per_push)
        return std::unexpected(SessionError{Error{ErrorCode::limit,"capnp-client","positive request and frame budgets are required"}});
    return CapnpClient{std::make_unique<Impl>(std::move(stream),options)};
}
SessionResult<std::uint64_t> CapnpClient::submit(CapnpMethodId method,::cx::Bytes message,std::stop_token stop) {
    if(!open())return closed<std::uint64_t>();
    auto result=impl_->calls.submit(method,message,stop);
    if(!result&&!impl_->transport.open())impl_->calls.close();
    return result;
}
SessionResult<void> CapnpClient::pump(std::stop_token stop) {
    if(!open())return closed<void>();
    return impl_->calls.pump(stop);
}
SessionResult<std::optional<::cx::Buffer>> CapnpClient::take(std::uint64_t id) {
    if(!impl_)return closed<std::optional<::cx::Buffer>>();
    return impl_->calls.take(id);
}
SessionResult<bool> CapnpClient::cancel(std::uint64_t id,std::stop_token stop) {
    if(!impl_)return closed<bool>();
    auto result=impl_->calls.cancel(id,stop);
    if(!result&&!impl_->transport.open())impl_->calls.close();
    return result;
}
SessionResult<::cx::Buffer> CapnpClient::call(CapnpMethodId method,::cx::Bytes message,std::stop_token stop) {
    if(stop.stop_requested())return fault<::cx::Buffer>(SessionFault::cancelled,method);
    if(!open())return closed<::cx::Buffer>();
    const auto deadline=Clock::now()+impl_->options.timeout;
    auto submitted=submit(method,message,stop);
    if(!submitted)return std::unexpected(submitted.error());
    const auto id=*submitted;
    auto remaining=[&]{return std::chrono::ceil<Ms>(std::max(Clock::duration::zero(),deadline-Clock::now()));};
    auto stopped=[&](SessionFault code)->SessionResult<::cx::Buffer>{
        const auto budget=remaining();
        if(code==SessionFault::cancelled&&budget>Ms{0}&&open()){
            auto cancelled=impl_->calls.cancel_for(id,budget,{});
            if(!cancelled)close();
        }else close();
        (void)impl_->calls.take(id); // This convenience call consumes its terminal result.
        return fault<::cx::Buffer>(code,method);
    };
    for(;;){
        if(stop.stop_requested())return stopped(SessionFault::cancelled);
        auto result=take(id);
        if(!result)return std::unexpected(result.error());
        if(*result)return std::move(**result);
        const auto wait=remaining();
        if(wait<=Ms{0})return stopped(SessionFault::deadline);
        auto received=impl_->calls.pump_for(wait,stop);
        if(!received){
            if(stop.stop_requested())return stopped(SessionFault::cancelled);
            if(transient(received.error())){
                if(remaining()<=Ms{0})return stopped(SessionFault::deadline);
                continue;
            }
            (void)impl_->calls.take(id);
            return std::unexpected(std::move(received.error()));
        }
    }
}
void CapnpClient::close() noexcept{if(impl_)impl_->calls.close();}
bool CapnpClient::open() const noexcept{return impl_&&!impl_->calls.closed()&&impl_->transport.open();}
std::size_t CapnpClient::pending() const noexcept{return impl_?impl_->calls.pending():0;}
std::size_t CapnpClient::retained() const noexcept{return impl_?impl_->calls.retained():0;}
std::size_t CapnpClient::retained_bytes() const noexcept{return impl_?impl_->calls.retained_bytes():0;}
} // namespace cx::ipc
