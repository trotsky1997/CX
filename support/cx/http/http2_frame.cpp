// SPDX-License-Identifier: Apache-2.0
#include <cx/http/http2_frame.hpp>

#include <algorithm>
#include <array>
#include <limits>

namespace cx::http {
namespace {
constexpr std::size_t header_size = 9;
constexpr std::size_t protocol_max = 0x00ffffffu;
unsigned octet(std::byte b) { return std::to_integer<unsigned char>(b); }
std::uint32_t read32(Bytes b, std::size_t p) {
    return (static_cast<std::uint32_t>(octet(b[p])) << 24) |
           (static_cast<std::uint32_t>(octet(b[p + 1])) << 16) |
           (static_cast<std::uint32_t>(octet(b[p + 2])) << 8) |
           static_cast<std::uint32_t>(octet(b[p + 3]));
}
void put32(std::vector<std::byte>& b, std::uint32_t v) {
    b.push_back(static_cast<std::byte>((v >> 24) & 255));
    b.push_back(static_cast<std::byte>((v >> 16) & 255));
    b.push_back(static_cast<std::byte>((v >> 8) & 255));
    b.push_back(static_cast<std::byte>(v & 255));
}
Result<void, Http2FrameError> shape(const Http2Frame& f) {
    const auto n = f.payload.size();
    const bool ack = (f.flags & 1u) != 0;
    switch (f.type) {
    case 0: // DATA
        if (f.stream_id == 0) return std::unexpected(Http2FrameError{Http2FrameErrorCode::invalid_stream_id, 5});
        if ((f.flags & 8u) && (n == 0 || octet(f.payload[0]) + 1u > n))
            return std::unexpected(Http2FrameError{Http2FrameErrorCode::invalid_padding, 9});
        break;
    case 1: // HEADERS
        if (f.stream_id == 0) return std::unexpected(Http2FrameError{Http2FrameErrorCode::invalid_stream_id, 5});
        { std::size_t p = (f.flags & 8u) ? 1u + (n ? octet(f.payload[0]) : n) : 0u;
          if (p > n) return std::unexpected(Http2FrameError{Http2FrameErrorCode::invalid_padding, 9});
          if (f.flags & 0x20u) { if (n - p < 5) return std::unexpected(Http2FrameError{Http2FrameErrorCode::invalid_priority, 9+p}); p += 5; if ((octet(f.payload[p-5]) & 0x7f) == f.stream_id) return std::unexpected(Http2FrameError{Http2FrameErrorCode::invalid_priority, 9+p-5}); } }
        break;
    case 2: if (f.stream_id == 0 || n != 5) return std::unexpected(Http2FrameError{Http2FrameErrorCode::invalid_priority, 9}); break;
    case 3: if (f.stream_id == 0 || n != 4) return std::unexpected(Http2FrameError{Http2FrameErrorCode::invalid_rst_stream, 9}); break;
    case 4:
        if (f.stream_id != 0 || (ack ? n != 0 : n % 6 != 0)) return std::unexpected(Http2FrameError{Http2FrameErrorCode::invalid_settings, 9});
        for (std::size_t p=0; p<n; p+=6) if (read32(f.payload, p+2) > 0x7fffffffu) return std::unexpected(Http2FrameError{Http2FrameErrorCode::invalid_settings, 9+p+2});
        break;
    case 6: if (f.stream_id != 0 || n != 8) return std::unexpected(Http2FrameError{Http2FrameErrorCode::invalid_ping, 9}); break;
    case 7: if (f.stream_id != 0 || n < 8) return std::unexpected(Http2FrameError{Http2FrameErrorCode::invalid_goaway, 9}); break;
    case 8: if (n != 4 || read32(f.payload,0) == 0 || (read32(f.payload,0) & 0x80000000u)) return std::unexpected(Http2FrameError{Http2FrameErrorCode::invalid_window_update, 9}); break;
    default: break; // Unknown frame types are retained without interpretation.
    }
    return {};
}
Result<Http2Frame, Http2FrameError> parse(Bytes b, Http2FrameOptions o) {
    if (b.size() < header_size) return std::unexpected(Http2FrameError{Http2FrameErrorCode::truncated_frame,b.size()});
    const std::size_t n=(octet(b[0])<<16)|(octet(b[1])<<8)|octet(b[2]);
    if (n > protocol_max || n > o.max_payload_bytes) return std::unexpected(Http2FrameError{Http2FrameErrorCode::payload_too_large,0});
    if (b.size() != header_size+n) return std::unexpected(Http2FrameError{Http2FrameErrorCode::invalid_frame_size,b.size()});
    if (octet(b[5]) & 0x80u) return std::unexpected(Http2FrameError{Http2FrameErrorCode::invalid_stream_id,5});
    Http2Frame f; f.type=octet(b[3]); f.flags=octet(b[4]); f.stream_id=read32(b,5);
    f.payload.assign(b.begin()+header_size,b.end());
    auto valid=shape(f); if (!valid) return std::unexpected(valid.error()); return f;
}
}
Result<std::vector<std::byte>, Http2FrameError> encode_http2_frame(const Http2Frame& f, Http2FrameOptions o) {
    if (f.stream_id > 0x7fffffffu) return std::unexpected(Http2FrameError{Http2FrameErrorCode::stream_id_out_of_range,5});
    if (f.payload.size() > protocol_max || f.payload.size() > o.max_payload_bytes) return std::unexpected(Http2FrameError{Http2FrameErrorCode::payload_too_large,0});
    auto valid=shape(f); if (!valid) return std::unexpected(valid.error());
    std::vector<std::byte> out; out.reserve(header_size+f.payload.size()); const auto n=static_cast<std::uint32_t>(f.payload.size());
    out.push_back(static_cast<std::byte>((n>>16)&255)); out.push_back(static_cast<std::byte>((n>>8)&255)); out.push_back(static_cast<std::byte>(n&255));
    out.push_back(static_cast<std::byte>(f.type)); out.push_back(static_cast<std::byte>(f.flags)); put32(out,f.stream_id); out.insert(out.end(),f.payload.begin(),f.payload.end()); return out;
}
Result<Http2Frame, Http2FrameError> decode_http2_frame(Bytes b, Http2FrameOptions o) { return parse(b,o); }
Http2FrameDecoder::Http2FrameDecoder(Http2FrameOptions o):options_(o){}
Result<Http2FrameStep,Http2FrameError> Http2FrameDecoder::feed(Bytes in,bool eof) {
    if(failed_) return std::unexpected(Http2FrameError{Http2FrameErrorCode::already_failed,0});
    Http2FrameStep s; while(s.consumed<in.size()) {
        if(pending_.size()<header_size) { auto k=std::min(header_size-pending_.size(),in.size()-s.consumed); pending_.insert(pending_.end(),in.begin()+s.consumed,in.begin()+s.consumed+k); s.consumed+=k; if(pending_.size()<header_size) break; }
        const std::size_t n=(octet(pending_[0])<<16)|(octet(pending_[1])<<8)|octet(pending_[2]);
        if(n>protocol_max || n>options_.max_payload_bytes) { failed_=true; return std::unexpected(Http2FrameError{Http2FrameErrorCode::payload_too_large,0}); }
        auto need=header_size+n; auto k=std::min(need-pending_.size(),in.size()-s.consumed); pending_.insert(pending_.end(),in.begin()+s.consumed,in.begin()+s.consumed+k); s.consumed+=k;
        if(pending_.size()==need) { auto f=parse(pending_,options_); if(!f){failed_=true; return std::unexpected(f.error());} ready_.push_back(std::move(*f)); pending_.clear(); ++s.produced; }
    }
    if(eof&&!pending_.empty()){failed_=true;return std::unexpected(Http2FrameError{Http2FrameErrorCode::truncated_frame,pending_.size()});} return s;
}
Result<Http2Frame,Http2FrameError> Http2FrameDecoder::take_frame(){if(failed_)return std::unexpected(Http2FrameError{Http2FrameErrorCode::already_failed,0});if(ready_.empty())return std::unexpected(Http2FrameError{Http2FrameErrorCode::invalid_frame_size,0});auto f=std::move(ready_.front());ready_.erase(ready_.begin());return f;}
bool Http2FrameDecoder::has_frame()const noexcept{return !ready_.empty();}
void Http2FrameDecoder::reset()noexcept{pending_.clear();ready_.clear();failed_=false;}
Result<bool,Http2FrameError> Http2ClientPrefaceDecoder::feed(Bytes b,bool eof){if(failed_)return std::unexpected(Http2FrameError{Http2FrameErrorCode::already_failed,matched_});if(complete_&&!b.empty())return std::unexpected(Http2FrameError{Http2FrameErrorCode::already_complete,matched_});for(auto x:b){if(matched_>=sizeof(http2_client_preface)-1||octet(x)!=static_cast<unsigned char>(http2_client_preface[matched_])){failed_=true;return std::unexpected(Http2FrameError{Http2FrameErrorCode::invalid_preface,matched_});}++matched_;}complete_=matched_==sizeof(http2_client_preface)-1;if(eof&&!complete_){failed_=true;return std::unexpected(Http2FrameError{Http2FrameErrorCode::truncated_frame,matched_});}return complete_;}
void Http2ClientPrefaceDecoder::reset()noexcept{matched_=0;complete_=false;failed_=false;}
} // namespace cx::http
