#include <cx/http/http2_priority.hpp>
#include <cx/http/http2_trailers.hpp>
// SPDX-License-Identifier: Apache-2.0
#include <cx/http/http2_connection.hpp>
#include <cx/http/http2_request_trailers.hpp>
#include <cx/http/http2_settings.hpp>

#include <algorithm>
#include <array>
#include <limits>
#include <iterator>
#include <utility>

namespace cx::http {
namespace {
constexpr std::uint8_t DATA = 0, HEADERS = 1, RST_STREAM = 3, SETTINGS = 4,
    PING = 6, GOAWAY = 7, WINDOW_UPDATE = 8, CONTINUATION = 9;
constexpr std::uint8_t END_STREAM = 1, ACK = 1, END_HEADERS = 4;
constexpr std::uint32_t FLOW_CONTROL_ERROR = 3, STREAM_CLOSED = 5,
    REFUSED_STREAM = 7, PROTOCOL_ERROR = 1, FRAME_SIZE_ERROR = 6;
std::uint32_t read32(const std::vector<std::byte>& p, std::size_t at) {
    return (std::uint32_t(std::to_integer<unsigned char>(p[at])) << 24) |
           (std::uint32_t(std::to_integer<unsigned char>(p[at+1])) << 16) |
           (std::uint32_t(std::to_integer<unsigned char>(p[at+2])) << 8) |
            std::uint32_t(std::to_integer<unsigned char>(p[at+3]));
}
void put32(std::vector<std::byte>& p, std::uint32_t v) {
    p.push_back(std::byte(v >> 24)); p.push_back(std::byte(v >> 16));
    p.push_back(std::byte(v >> 8)); p.push_back(std::byte(v));
}
}

Http2Connection::Http2Connection(Http2ConnectionOptions o)
    : options_(o), decoder_(o.header_table_size,hpack::Limits{o.max_header_fields,o.max_header_list_bytes}), connection_window_(o.connection_window) {
    if (options_.initial_stream_window > 0x7fffffff) options_.initial_stream_window = 65535;
    if (options_.connection_window > 0x7fffffff) options_.connection_window = 65535;
    if (options_.max_frame_size < 16384 || options_.max_frame_size > 16777215) options_.max_frame_size = 16384;
}

void Http2Connection::send_settings(const Http2Settings& s) {
    auto encoded=encode_http2_settings(s,Http2SettingsSender::server);
    if(!std::holds_alternative<std::vector<std::byte>>(encoded)||local_settings_pending_.size()>=16)return;
    Http2Frame f;f.type=SETTINGS;
    f.payload=std::move(std::get<std::vector<std::byte>>(encoded));
    local_settings_pending_.push_back(s);
    outbound_.push_back(std::move(f));
}

void Http2Connection::queue_window_update(std::uint32_t id, std::uint32_t n) {
    if (!n || n > 0x7fffffff) return;
    Http2Frame f; f.type = WINDOW_UPDATE; f.stream_id = id; put32(f.payload, n); outbound_.push_back(std::move(f));
}
void Http2Connection::queue_rst(std::uint32_t id, std::uint32_t code) {
    Http2Frame f; f.type = RST_STREAM; f.stream_id = id; put32(f.payload, code); outbound_.push_back(std::move(f));
}

Result<void, Http2ConnectionError> Http2Connection::receive(const Http2Frame& f) {
    if (closed_) return std::unexpected(Http2ConnectionError{Http2ConnectionErrorCode::connection_closed});
    if (continuation_stream_ && (f.type != CONTINUATION || f.stream_id != continuation_stream_))
        return std::unexpected(Http2ConnectionError{Http2ConnectionErrorCode::protocol_error, continuation_stream_});
    if (f.type == SETTINGS) {
        if(f.stream_id)return std::unexpected(Http2ConnectionError{Http2ConnectionErrorCode::protocol_error});
        auto decoded=decode_http2_settings(f.payload,(f.flags&ACK)!=0,Http2SettingsSender::client);
        auto error_code=[](Http2SettingsErrorCode code){
            return code==Http2SettingsErrorCode::frame_size_error?Http2ConnectionErrorCode::frame_size_error:
                code==Http2SettingsErrorCode::flow_control_error?Http2ConnectionErrorCode::flow_control_error:
                Http2ConnectionErrorCode::protocol_error;
        };
        if(auto* failure=std::get_if<Http2SettingsError>(&decoded))
            return std::unexpected(Http2ConnectionError{error_code(failure->code)});
        const auto& payload=std::get<Http2SettingsPayload>(decoded);
        if(payload.ack){
            if(local_settings_pending_.empty())return std::unexpected(Http2ConnectionError{Http2ConnectionErrorCode::protocol_error});
            acknowledged_settings_=local_settings_pending_.front();
            local_settings_pending_.erase(local_settings_pending_.begin());
            return {};
        }
        auto settings=apply_http2_settings(peer_,payload,Http2SettingsSender::client);
        if(auto* failure=std::get_if<Http2SettingsError>(&settings))
            return std::unexpected(Http2ConnectionError{error_code(failure->code)});
        const auto next=std::get<Http2Settings>(settings);
        // Repeated initial-window entries affect windows in wire order.
        std::int64_t initial=peer_.initial_window_size;
        std::vector<std::int64_t> windows;
        windows.reserve(streams_.size());
        for(const auto& item:streams_)windows.push_back(item.second.send_window);
        for(const auto& entry:payload.entries)if(entry.id==static_cast<std::uint16_t>(Http2SettingsId::initial_window_size)){
            const auto delta=static_cast<std::int64_t>(entry.value)-initial;
            for(std::size_t i=0;i<windows.size();++i){
                if(windows[i]+delta>0x7fffffff)
                    return std::unexpected(Http2ConnectionError{Http2ConnectionErrorCode::flow_control_error,streams_[i].first});
                windows[i]+=delta;
            }
            initial=entry.value;
        }
        for(std::size_t i=0;i<windows.size();++i)streams_[i].second.send_window=windows[i];
        peer_=next;
        Http2Frame ack;ack.type=SETTINGS;ack.flags=ACK;outbound_.push_back(std::move(ack));
        return {};
    }
    if (f.type == PING) {
        if (f.stream_id || f.payload.size() != 8) return std::unexpected(Http2ConnectionError{Http2ConnectionErrorCode::frame_size_error});
        if (!(f.flags & ACK)) { Http2Frame ack=f; ack.flags=ACK; outbound_.push_back(std::move(ack)); }
        events_.push_back(Http2Event{Http2EventType::ping, 0, {}, f.payload}); return {};
    }
    if (f.type == http2_priority_frame_type) {
        auto p = decode_http2_priority(f);
        if (!p) return std::unexpected(p.error());
        Http2Event event{Http2EventType::priority, f.stream_id};
        event.priority_dependency = p->dependency;
        event.priority_weight = p->weight;
        event.priority_exclusive = p->exclusive;
        events_.push_back(std::move(event));
        return {};
    }
    if (f.type == HEADERS) return receive_headers(f);
    if (f.type == CONTINUATION) {
        if (!continuation_stream_ || f.stream_id != continuation_stream_) return std::unexpected(Http2ConnectionError{Http2ConnectionErrorCode::protocol_error, f.stream_id});
        if (header_block_.size() + f.payload.size() > options_.max_header_block_bytes) return std::unexpected(Http2ConnectionError{Http2ConnectionErrorCode::header_block_too_large, f.stream_id});
        header_block_.insert(header_block_.end(), f.payload.begin(), f.payload.end());
        if (f.flags & END_HEADERS) return finish_header_block(f.stream_id, continuation_end_stream_);
        return {};
    }
    if (f.type == DATA) {
        if (!f.stream_id) return std::unexpected(Http2ConnectionError{Http2ConnectionErrorCode::protocol_error});
        auto it = std::find_if(streams_.begin(), streams_.end(), [&](auto& x){return x.first==f.stream_id;});
        if (it == streams_.end() || it->second.remote_closed || it->second.reset) return std::unexpected(Http2ConnectionError{Http2ConnectionErrorCode::stream_closed, f.stream_id});
        std::size_t off=0, len=f.payload.size();
        if (f.flags & 8) { if (!len || std::to_integer<unsigned char>(f.payload[0]) >= len) return std::unexpected(Http2ConnectionError{Http2ConnectionErrorCode::protocol_error, f.stream_id}); auto pad=std::to_integer<unsigned char>(f.payload[0]); off=1; len-=pad+1; }
        auto flow=f.payload.size();
        if(static_cast<std::int64_t>(flow)>connection_window_ || static_cast<std::int64_t>(flow)>it->second.window)
            return std::unexpected(Http2ConnectionError{Http2ConnectionErrorCode::flow_control_error,f.stream_id});
        connection_window_-=static_cast<std::int64_t>(flow);it->second.window-=static_cast<std::int64_t>(flow);
        if (len > options_.max_body_bytes-it->second.body_bytes) { queue_rst(f.stream_id, REFUSED_STREAM); it->second.reset=true;(void)drain_.complete_stream(f.stream_id); connection_window_+=static_cast<std::int64_t>(flow);queue_window_update(0,static_cast<std::uint32_t>(flow));events_.push_back(Http2Event{Http2EventType::reset_stream, f.stream_id, {}, {}, REFUSED_STREAM}); return {}; }
        it->second.body_bytes += len;
        Http2Event e; e.type=Http2EventType::data; e.stream_id=f.stream_id; e.flow_bytes=flow; e.data.assign(f.payload.begin()+off, f.payload.begin()+off+len); events_.push_back(std::move(e));
        it->second.receive_pending+=static_cast<std::uint32_t>(flow);
        if(!options_.defer_receive_credit) {auto credit=consume(f.stream_id,flow);if(!credit)return credit;}
        if (f.flags & END_STREAM) { it->second.remote_closed=true; events_.push_back(Http2Event{Http2EventType::end_stream, f.stream_id}); }
        return {};
    }
    if (f.type == RST_STREAM) {
        if (!f.stream_id || f.payload.size()!=4) return std::unexpected(Http2ConnectionError{Http2ConnectionErrorCode::frame_size_error, f.stream_id});
        auto it=std::find_if(streams_.begin(),streams_.end(),[&](auto& x){return x.first==f.stream_id;});
        if (it==streams_.end()) return std::unexpected(Http2ConnectionError{Http2ConnectionErrorCode::stream_closed,f.stream_id});
        it->second.reset=true; events_.push_back(Http2Event{Http2EventType::reset_stream,f.stream_id,{}, {},read32(f.payload,0)}); return {};
    }
    if (f.type == WINDOW_UPDATE) {
        if (f.payload.size()!=4) return std::unexpected(Http2ConnectionError{Http2ConnectionErrorCode::frame_size_error,f.stream_id});
        const auto amount=read32(f.payload,0)&0x7fffffff;
        if(!amount)return std::unexpected(Http2ConnectionError{Http2ConnectionErrorCode::protocol_error,f.stream_id});
        std::int64_t* window=&send_connection_window_;
        if(f.stream_id) {
            auto stream=std::find_if(streams_.begin(),streams_.end(),[&](const auto& entry){return entry.first==f.stream_id;});
            if(stream==streams_.end()) {
                if(f.stream_id<=last_client_stream_id_)return {};
                return std::unexpected(Http2ConnectionError{Http2ConnectionErrorCode::protocol_error,f.stream_id});
            }
            window=&stream->second.send_window;
        }
        if(*window+amount>0x7fffffff)
            return std::unexpected(Http2ConnectionError{Http2ConnectionErrorCode::flow_control_error,f.stream_id});
        *window+=amount;
        return {};
    }
    if (f.type == GOAWAY) {
        if (f.stream_id || f.payload.size()<8) return std::unexpected(Http2ConnectionError{Http2ConnectionErrorCode::frame_size_error});
        shutdown_=true; closed_=true; Http2Event e; e.type=Http2EventType::goaway; e.last_stream_id=read32(f.payload,0)&0x7fffffff; e.error_code=read32(f.payload,4); if (f.payload.size()>8) e.debug.assign(reinterpret_cast<const char*>(f.payload.data()+8),f.payload.size()-8); events_.push_back(std::move(e)); return {};
    }
    return {};
}

Result<void, Http2ConnectionError> Http2Connection::receive_headers(const Http2Frame& f) {
    if (!f.stream_id || !(f.stream_id&1)) return std::unexpected(Http2ConnectionError{Http2ConnectionErrorCode::protocol_error,f.stream_id});
    auto it=std::find_if(streams_.begin(),streams_.end(),[&](auto& x){return x.first==f.stream_id;});
    if (it==streams_.end()) {
        if (f.stream_id<=last_client_stream_id_) return std::unexpected(Http2ConnectionError{Http2ConnectionErrorCode::protocol_error,f.stream_id});
        last_client_stream_id_=f.stream_id;
        if (shutdown_ || active_streams()>=options_.max_active_streams) return std::unexpected(Http2ConnectionError{Http2ConnectionErrorCode::stream_limit,f.stream_id});
        if(!drain_.accept_stream(f.stream_id))return std::unexpected(Http2ConnectionError{Http2ConnectionErrorCode::stream_limit,f.stream_id});
        streams_.push_back({f.stream_id,Stream{options_.initial_stream_window}}); it=std::prev(streams_.end());
        it->second.send_window=peer_.initial_window_size;
    } else if (it->second.remote_closed || it->second.reset) return std::unexpected(Http2ConnectionError{Http2ConnectionErrorCode::stream_closed,f.stream_id});
    std::size_t off=0,end=f.payload.size();
    if (f.flags&8) { if (end==0) return std::unexpected(Http2ConnectionError{Http2ConnectionErrorCode::protocol_error,f.stream_id}); auto pad=std::to_integer<unsigned char>(f.payload[0]); off=1; if (pad>end-off) return std::unexpected(Http2ConnectionError{Http2ConnectionErrorCode::protocol_error,f.stream_id}); end-=pad; }
    if (f.flags & 0x20) {
        if (end - off < 5) return std::unexpected(Http2ConnectionError{Http2ConnectionErrorCode::frame_size_error, f.stream_id});
        Http2Frame priority;
        priority.type = http2_priority_frame_type; priority.stream_id = f.stream_id;
        priority.payload.assign(f.payload.begin() + off, f.payload.begin() + off + 5);
        auto parsed = decode_http2_priority(priority);
        if (!parsed) return std::unexpected(parsed.error());
        Http2Event event{Http2EventType::priority, f.stream_id};
        event.priority_dependency = parsed->dependency;
        event.priority_weight = parsed->weight;
        event.priority_exclusive = parsed->exclusive;
        events_.push_back(std::move(event));
        off += 5;
    }
    header_block_.assign(f.payload.begin()+off,f.payload.begin()+end); if (header_block_.size()>options_.max_header_block_bytes) return std::unexpected(Http2ConnectionError{Http2ConnectionErrorCode::header_block_too_large,f.stream_id});
    continuation_end_stream_=(f.flags&END_STREAM)!=0;
    if (f.flags&END_HEADERS) return finish_header_block(f.stream_id,continuation_end_stream_);
    continuation_stream_=f.stream_id; return {};
}

Result<void, Http2ConnectionError> Http2Connection::finish_header_block(std::uint32_t id, bool end_stream) {
    std::vector<std::uint8_t> bytes; bytes.reserve(header_block_.size()); for(auto b:header_block_) bytes.push_back(std::to_integer<std::uint8_t>(b));
    auto decoded=decoder_.decode(bytes); header_block_.clear(); continuation_stream_=0;
    if (!decoded) { queue_rst(id,PROTOCOL_ERROR); return std::unexpected(Http2ConnectionError{Http2ConnectionErrorCode::hpack_error,id}); }
    auto it=std::find_if(streams_.begin(),streams_.end(),[&](auto& x){return x.first==id;}); if(it==streams_.end()) return std::unexpected(Http2ConnectionError{Http2ConnectionErrorCode::stream_closed,id});
    const bool trailers = it->second.headers_seen;
    if (trailers && !request_trailers_from_http2(id,end_stream,*decoded))
        return std::unexpected(Http2ConnectionError{Http2ConnectionErrorCode::protocol_error, id});
    it->second.headers_seen = true;
    Http2Event e;
    e.type = trailers ? Http2EventType::trailers : Http2EventType::headers;
    e.stream_id = id; e.headers = std::move(*decoded);
    events_.push_back(std::move(e));
    if(end_stream) { it->second.remote_closed=true; events_.push_back(Http2Event{Http2EventType::end_stream,id}); }
    return {};
}

void Http2Connection::graceful_shutdown(std::uint32_t code, std::string debug) {
    if(shutdown_)return;shutdown_=true;
    drain_.begin(code,std::move(debug));
}

std::vector<Http2Frame> Http2Connection::take_outbound() {
    auto result=std::move(outbound_);outbound_.clear();
    auto closing=drain_.take_outbound();
    result.insert(result.end(),std::make_move_iterator(closing.begin()),std::make_move_iterator(closing.end()));
    return result;
}
std::vector<Http2Event> Http2Connection::take_events() { auto v=std::move(events_); events_.clear(); return v; }
bool Http2Connection::closed() const noexcept { return closed_; }
std::uint32_t Http2Connection::last_client_stream_id() const noexcept { return last_client_stream_id_; }
std::size_t Http2Connection::active_streams() const noexcept { return std::count_if(streams_.begin(),streams_.end(),[](auto& x){return !x.second.reset&&(!x.second.remote_closed||!x.second.local_closed);}); }

std::int64_t Http2Connection::send_stream_window(std::uint32_t id) const noexcept {
    for(const auto& [key,stream]:streams_)if(key==id)return stream.send_window;
    return 0;
}
Result<void,Http2ConnectionError> Http2Connection::sent(std::uint32_t id,std::size_t bytes,bool end) {
    auto it=std::find_if(streams_.begin(),streams_.end(),[&](const auto& entry){return entry.first==id;});
    if(it==streams_.end() || it->second.reset || it->second.local_closed)
        return std::unexpected(Http2ConnectionError{Http2ConnectionErrorCode::stream_closed,id});
    if(bytes && (send_connection_window_<0 || it->second.send_window<0 ||
        bytes>static_cast<std::uint64_t>(send_connection_window_) || bytes>static_cast<std::uint64_t>(it->second.send_window)))
        return std::unexpected(Http2ConnectionError{Http2ConnectionErrorCode::flow_control_error,id});
    send_connection_window_-=static_cast<std::int64_t>(bytes);
    it->second.send_window-=static_cast<std::int64_t>(bytes);
    if(end) {
        it->second.local_closed=true;
        if(it->second.remote_closed)(void)drain_.complete_stream(id);
        if(it->second.remote_closed&&!it->second.receive_pending)streams_.erase(it);
    }
    return {};
}
Result<void,Http2ConnectionError> Http2Connection::consume(std::uint32_t id,std::size_t bytes){
    auto stream=std::find_if(streams_.begin(),streams_.end(),[&](const auto& entry){return entry.first==id;});
    if(stream==streams_.end()||stream->second.reset)
        return std::unexpected(Http2ConnectionError{Http2ConnectionErrorCode::stream_closed,id});
    if(bytes>stream->second.receive_pending)
        return std::unexpected(Http2ConnectionError{Http2ConnectionErrorCode::flow_control_error,id});
    if(bytes){
        stream->second.receive_pending-=static_cast<std::uint32_t>(bytes);
        stream->second.window+=bytes;connection_window_+=bytes;
        queue_window_update(0,static_cast<std::uint32_t>(bytes));
        queue_window_update(id,static_cast<std::uint32_t>(bytes));
    }
    if(!stream->second.receive_pending&&stream->second.remote_closed&&stream->second.local_closed){
        (void)drain_.complete_stream(id);streams_.erase(stream);
    }
    return {};
}
void Http2Connection::discard_stream(std::uint32_t id) {
    auto stream=std::find_if(streams_.begin(),streams_.end(),[&](const auto& entry){return entry.first==id;});
    if(stream==streams_.end())return;
    const auto pending=stream->second.receive_pending;
    if(pending){connection_window_+=pending;queue_window_update(0,pending);}
    (void)drain_.complete_stream(id);
    streams_.erase(stream);
}
} // namespace cx::http
