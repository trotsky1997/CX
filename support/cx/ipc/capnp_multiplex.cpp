#include <cx/ipc/capnp_multiplex.hpp>
namespace cx::ipc {
namespace {
auto fault(SessionFault code,CapnpMethodId method={}) {
    return std::unexpected(SessionError{SessionDiagnostic{code,method}});
}
}
SessionResult<std::uint64_t> CapnpMultiplexer::submit(CapnpMethodId method,::cx::Bytes payload,std::stop_token stop) {
    if(stop.stop_requested())return fault(SessionFault::cancelled,method);
    if(options_.timeout<=std::chrono::milliseconds{0} || options_.timeout>std::chrono::milliseconds{300000})
        return fault(SessionFault::invalid_timeout,method);
    auto message=encode_capnp_session_message(method,payload,options_);
    if(!message)return std::unexpected(message.error());
    auto id=transport_.submit(PayloadFormat::capnp,std::move(*message),options_.timeout,stop);
    if(!id)return std::unexpected(SessionError{id.error()});
    try { pending_.emplace(*id,method); }
    catch (...) { close(); throw; }
    return *id;
}
SessionResult<std::optional<RequestMultiplexer::Event>> CapnpMultiplexer::pump(std::stop_token stop) {
    return pump_for(options_.timeout,stop);
}
SessionResult<std::optional<RequestMultiplexer::Event>> CapnpMultiplexer::pump_for(std::chrono::milliseconds timeout,std::stop_token stop) {
    if(timeout<=std::chrono::milliseconds{0}||timeout>std::chrono::milliseconds{300000})return fault(SessionFault::invalid_timeout);
    if(stop.stop_requested())return fault(SessionFault::cancelled);
    auto result=transport_.pump(timeout,stop);
    if(!result){if(!transport_.open())pending_.clear();return std::unexpected(SessionError{result.error()});}
    return std::move(*result);
}
SessionResult<std::optional<::cx::Buffer>> CapnpMultiplexer::take(std::uint64_t id) {
    auto found=pending_.find(id);
    if(found==pending_.end())return fault(SessionFault::wrong_id);
    auto frame=transport_.take(id);
    if(!frame)return std::optional<::cx::Buffer>{};
    const auto method=found->second;pending_.erase(found);
    if(frame->kind==FrameKind::error)return fault(SessionFault::remote_error,method);
    if(frame->kind!=FrameKind::response || frame->format!=PayloadFormat::capnp)return fault(SessionFault::wrong_format,method);
    auto message=decode_capnp_session_message(frame->payload.bytes(),options_);
    if(!message)return std::unexpected(message.error());
    if(!(message->method==method))return fault(SessionFault::wrong_format,method);
    return std::optional<::cx::Buffer>{std::move(message->payload)};
}
SessionResult<void> CapnpMultiplexer::cancel(std::uint64_t id,std::stop_token stop) {
    return cancel_for(id,options_.timeout,stop);
}
SessionResult<void> CapnpMultiplexer::cancel_for(std::uint64_t id,std::chrono::milliseconds timeout,std::stop_token stop) {
    auto found=pending_.find(id);if(found==pending_.end())return fault(SessionFault::wrong_id);
    if(timeout<=std::chrono::milliseconds{0}||timeout>std::chrono::milliseconds{300000})return fault(SessionFault::invalid_timeout,found->second);
    if(stop.stop_requested())return fault(SessionFault::cancelled,found->second);
    auto cancelled=transport_.cancel(id,timeout,stop);
    if(!cancelled)return std::unexpected(SessionError{cancelled.error()});
    pending_.erase(found);return {};
}
void CapnpMultiplexer::close() noexcept {transport_.close();pending_.clear();}
}
