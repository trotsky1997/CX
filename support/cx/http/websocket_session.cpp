// SPDX-License-Identifier: Apache-2.0
#include <cx/http/websocket_session.hpp>
#include <algorithm>
#include <span>

namespace cx::http {
namespace {
ExchangeError session_error(ExchangeErrorCode code, std::string operation) {
    return {code,std::move(operation),0};
}
ExchangeError websocket_error(WebSocketError error) {
    return session_error(error.code==WebSocketErrorCode::frame_limit ||
                         error.code==WebSocketErrorCode::message_limit
                         ? ExchangeErrorCode::limit : ExchangeErrorCode::body,
                         "WebSocket frame error " + std::to_string(static_cast<unsigned>(error.code)));
}

std::uint16_t failure_status(WebSocketErrorCode code) {
    switch (code) {
    case WebSocketErrorCode::invalid_utf8:
        return 1007;
    case WebSocketErrorCode::frame_limit:
    case WebSocketErrorCode::message_limit:
        return 1009;
    case WebSocketErrorCode::unexpected_eof:
    case WebSocketErrorCode::already_failed:
    case WebSocketErrorCode::already_complete:
        return 0;
    default:
        return 1002;
    }
}
}
WebSocketSession::WebSocketSession(net::TcpStream& stream, WebSocketLimits limits,
        std::vector<std::byte> initial, bool eof, std::size_t read_size, std::stop_token stop,
        std::string subprotocol)
    : WebSocketSession(ServerTransport{stream},limits,std::move(initial),eof,read_size,stop,std::move(subprotocol)) {}
WebSocketSession::WebSocketSession(ServerTransport stream, WebSocketLimits limits,
        std::vector<std::byte> initial, bool eof, std::size_t read_size, std::stop_token stop,
        std::string subprotocol)
    : stream_(std::move(stream)),limits_(limits),decoder_(WebSocketEndpoint::server,limits),
      initial_(std::move(initial)),read_buffer_(std::max<std::size_t>(1,read_size)),stop_(stop),
      subprotocol_(std::move(subprotocol)),eof_(eof) {}

Result<void,ExchangeError> WebSocketSession::write(Bytes bytes) {
    while(!bytes.empty()) {
        if(stop_.stop_requested())
            return std::unexpected(session_error(ExchangeErrorCode::write,"WebSocket cancelled"));
        auto result=stream_.write_some(bytes);
        if(!result)
            return std::unexpected(ExchangeError{ExchangeErrorCode::write,result.error().operation,result.error().native_error});
        if(!*result || *result>bytes.size())
            return std::unexpected(session_error(ExchangeErrorCode::write,"WebSocket short write"));
        bytes=bytes.subspan(*result);
    }
    return {};
}
Result<void,ExchangeError> WebSocketSession::send_frame(WebSocketOpcode opcode, Bytes bytes) {
    if(sent_frames_>=limits_.max_frames || bytes.size()>limits_.max_frame_bytes)
        return std::unexpected(session_error(ExchangeErrorCode::limit,"WebSocket send frame budget"));
    auto encoded=websocket_encode_frame(WebSocketEndpoint::server,opcode,true,bytes);
    if(!encoded) return std::unexpected(websocket_error(encoded.error()));
    auto result=write(*encoded);
    if(result) ++sent_frames_;
    return result;
}
Result<void,ExchangeError> WebSocketSession::send_message(WebSocketOpcode opcode,Bytes bytes) {
    if(close_sent_ || close_received_)
        return std::unexpected(session_error(ExchangeErrorCode::write,"WebSocket already closing"));
    if(bytes.size()>limits_.max_message_bytes || !limits_.max_frame_bytes)
        return std::unexpected(session_error(ExchangeErrorCode::limit,"WebSocket send message budget"));
    const auto frame_size=std::min<std::size_t>(limits_.max_frame_bytes,16384);
    const auto frame_count=bytes.empty()?1u:1+(bytes.size()-1)/frame_size;
    if(frame_count>limits_.max_frames-sent_frames_)
        return std::unexpected(session_error(ExchangeErrorCode::limit,"WebSocket send frame budget"));
    auto encoded=websocket_encode_message(WebSocketEndpoint::server,opcode,bytes,frame_size);
    if(!encoded) return std::unexpected(websocket_error(encoded.error()));
    auto result=write(*encoded);
    if(result) sent_frames_+=frame_count;
    return result;
}
Result<void,ExchangeError> WebSocketSession::send_text(std::string_view text) {
    return send_message(WebSocketOpcode::text,std::as_bytes(std::span(text.data(),text.size())));
}
Result<void,ExchangeError> WebSocketSession::send_binary(Bytes data) {
    return send_message(WebSocketOpcode::binary,data);
}
Result<void,ExchangeError> WebSocketSession::ping(Bytes data) {
    if(close_sent_ || close_received_)
        return std::unexpected(session_error(ExchangeErrorCode::write,"WebSocket already closing"));
    return send_frame(WebSocketOpcode::ping,data);
}
Result<void,ExchangeError> WebSocketSession::close(std::uint16_t code,std::string_view reason) {
    if(close_sent_) return {};
    if(reason.size()>123) return std::unexpected(session_error(ExchangeErrorCode::limit,"WebSocket close reason budget"));
    std::vector<std::byte> payload{std::byte(code>>8),std::byte(code&255)};
    const auto data=std::as_bytes(std::span(reason.data(),reason.size()));
    payload.insert(payload.end(),data.begin(),data.end());
    auto result=send_frame(WebSocketOpcode::close,payload);
    if(result) close_sent_=true;
    return result;
}
Result<void,ExchangeError> WebSocketSession::close_and_wait(std::uint16_t code, std::string_view reason) {
    auto sent = close(code, reason);
    if (!sent) return sent;
    while (!close_received_) {
        auto event = receive();
        if (!event) return std::unexpected(event.error());
    }
    return {};
}

Result<WebSocketEvent,ExchangeError> WebSocketSession::receive() {
    while(events_.empty()) {
        if(stop_.stop_requested())
            return std::unexpected(session_error(ExchangeErrorCode::read,"WebSocket cancelled"));
        if(close_received_ || decoder_.complete())
            return std::unexpected(session_error(ExchangeErrorCode::early_eof,"WebSocket closed"));
        Bytes available;
        if(!initial_.empty()) available=initial_;
        else if(!eof_) {
            auto got=stream_.read_some(read_buffer_);
            if(!got) return std::unexpected(ExchangeError{ExchangeErrorCode::read,got.error().operation,got.error().native_error});
            if(got->count>read_buffer_.size() || (!got->count && !got->eof))
                return std::unexpected(session_error(ExchangeErrorCode::read,"WebSocket empty read"));
            available=Bytes(read_buffer_.data(),got->count);
            eof_=got->eof;
        }
        auto step=decoder_.feed(available,eof_);
        initial_.clear();
        if(!step) {
            const auto status = failure_status(step.error().code);
            if (status && !close_sent_ && !stop_.stop_requested())
                (void)close(status);
            return std::unexpected(websocket_error(step.error()));
        }
        for(auto& event:step->events) events_.push_back(std::move(event));
        if(eof_ && events_.empty())
            return std::unexpected(session_error(ExchangeErrorCode::early_eof,"WebSocket peer closed"));
    }
    auto event=std::move(events_.front());
    events_.pop_front();
    if(event.kind==WebSocketEventKind::ping && !close_sent_) {
        auto sent=send_frame(WebSocketOpcode::pong,event.payload);
        if(!sent) return std::unexpected(sent.error());
    } else if(event.kind==WebSocketEventKind::close) {
        close_received_=true;
        if(!close_sent_) {
            auto sent=send_frame(WebSocketOpcode::close,event.payload);
            if(!sent) return std::unexpected(sent.error());
            close_sent_=true;
        }
    }
    return event;
}
Response websocket_response(const Request& request,WebSocketHandler handler,
        const WebSocketHandshakeOptions& handshake,WebSocketLimits limits) {
    if(!handler || !limits.max_frames || !limits.max_frame_bytes || !limits.max_message_bytes) {
        Response response; response.status=500; response.reason="Internal Server Error";
        return response;
    }
    auto result=websocket_handshake(request,handshake);
    if(auto* error=std::get_if<WebSocketHandshakeError>(&result)) return std::move(error->response);
    auto response=std::get<Response>(std::move(result));
    response.websocket=std::make_shared<WebSocketUpgrade>(WebSocketUpgrade{limits,std::move(handler)});
    return response;
}
} // namespace cx::http
