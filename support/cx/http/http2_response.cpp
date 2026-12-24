// SPDX-License-Identifier: Apache-2.0
#include <cx/http/http2_response.hpp>
#include <cx/http/http2_response_length.hpp>
#include <cx/http/http2_message.hpp>
#include <cx/http/http2_trailers.hpp>
#include <cctype>
#include <algorithm>
#include <array>
#include <limits>
#include <string>
#include <string_view>
#include <utility>

namespace cx::http {
Http2ResponseSendPlan::Http2ResponseSendPlan(std::uint32_t stream_id,
    std::size_t frame_size, hpack::Block headers, std::vector<std::byte> body,
    std::optional<ResponseStream> stream, hpack::Block trailers, std::size_t max_stream_bytes,
    bool declared_empty_stream)
    : stream_id_(stream_id), frame_size_(frame_size), headers_(std::move(headers)),
      body_(std::move(body)), stream_(std::move(stream)), trailers_(std::move(trailers)),
      max_stream_bytes_(max_stream_bytes), declared_empty_stream_(declared_empty_stream) {}

bool Http2ResponseSendPlan::done() const noexcept {
    return !failure_ && headers_done_ && (stream_ ? stream_finished_ : body_offset_ == body_.size());
}

std::optional<Http2Frame> Http2ResponseSendPlan::next(std::int64_t connection_window,
                                                     std::int64_t stream_window) {
    if (done() || failure_) return std::nullopt;
    Http2Frame frame;
    frame.stream_id=stream_id_;
    auto take_header=[&](const hpack::Block& block,std::size_t& offset,bool end_stream){
        const bool first=offset==0;
        const auto count=std::min(frame_size_,block.size()-offset);
        frame.type=first?0x01:0x09;
        if(first&&end_stream)frame.flags|=0x01;
        for(std::size_t i=0;i<count;++i)frame.payload.push_back(static_cast<std::byte>(block[offset+i]));
        offset+=count;
        if(offset==block.size())frame.flags|=0x04;
    };
    if(!headers_done_) {
        take_header(headers_,header_offset_,!stream_&&body_.empty());
        headers_done_=header_offset_==headers_.size();
        return frame;
    }
    const auto credit = std::min(connection_window, stream_window);
    if(stream_) {
        // Require demand before the first pull. An active producer can still
        // signal EOF so a closing frame can be sent without DATA credit.
        if (credit <= 0 && producer_calls_ == 0 && !declared_empty_stream_) return std::nullopt;
        while(body_offset_==body_.size()&&!stream_eof_) {
            body_.clear();body_offset_=0;
            if(producer_calls_>=stream_->max_producer_calls) {
                failure_=Http2ResponseError{Http2ResponseErrorCode::response_limit};
                return std::nullopt;
            }
            ++producer_calls_;
            try {
                auto produced=stream_->producer();
                if(!produced){failure_=Http2ResponseError{Http2ResponseErrorCode::producer_failed};return std::nullopt;}
                if(!*produced){stream_eof_=true;break;}
                if((**produced).size()>max_stream_bytes_-body_sent_) {
                    failure_=Http2ResponseError{Http2ResponseErrorCode::response_limit};return std::nullopt;
                }
                body_=std::move(**produced);
            } catch(...) {
                failure_=Http2ResponseError{Http2ResponseErrorCode::producer_failed};return std::nullopt;
            }
        }
        if(stream_eof_&&body_offset_==body_.size()) {
            if(!trailers_.empty()) {
                take_header(trailers_,trailer_offset_,true);
                stream_finished_=trailer_offset_==trailers_.size();
            } else {
                frame.type=0;frame.flags=0x01;stream_finished_=true;
            }
            return frame;
        }
    }
    if(credit<=0)return std::nullopt;
    const auto count=std::min({frame_size_,body_.size()-body_offset_,
        static_cast<std::size_t>(std::min<std::uint64_t>(static_cast<std::uint64_t>(credit),
            std::numeric_limits<std::size_t>::max()))});
    frame.type=0;
    frame.payload.assign(body_.begin()+body_offset_,body_.begin()+body_offset_+count);
    body_offset_+=count;body_sent_+=count;
    if(!stream_&&body_offset_==body_.size())frame.flags|=0x01;
    return frame;
}

Http2ResponseEncoder::Http2ResponseEncoder(std::uint32_t table_size, hpack::Limits limits)
    : encoder_(table_size, limits) { encoder_.use_huffman(); }

void Http2ResponseEncoder::set_table_size(std::uint32_t size) {
    encoder_.set_table_size(size);
}

std::expected<Http2ResponseSendPlan, Http2ResponseError>
Http2ResponseEncoder::plan(std::uint32_t stream_id, const Response& response,
                           std::size_t frame_size, std::size_t max_stream_bytes) {
    using Code = Http2ResponseErrorCode;
    if (stream_id == 0 || stream_id > 0x7fffffffU)
        return std::unexpected(Http2ResponseError{Code::invalid_stream_id});
    if (frame_size == 0 || frame_size > 0xffffffU)
        return std::unexpected(Http2ResponseError{Code::invalid_frame_size});
    if (response.status < 200 || response.status > 599)
        return std::unexpected(Http2ResponseError{Code::invalid_status});
    if (response.websocket || (response.stream && (!response.stream->producer || !response.body.empty())))
        return std::unexpected(Http2ResponseError{Code::unsupported_response});
    if ((response.status == 204 || response.status == 205 || response.status == 304) &&
        (!response.body.empty() || response.stream))
        return std::unexpected(Http2ResponseError{Code::forbidden_body});

    auto fields=response_to_http2(response);
    if(!fields)return std::unexpected(Http2ResponseError{Code::invalid_header});
    for(auto& field:*fields)
        if(field.name=="set-cookie" || field.name=="authorization")field.never_index=true;
    hpack::Block trailers;
    if(response.stream && !response.stream->trailers.entries().empty()) {
        std::vector<hpack::Field> trailing;
        for(const auto& field:response.stream->trailers.entries()) {
            std::string name=field.name;
            for(auto& c:name)c=static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            trailing.push_back({std::move(name),field.value,true});
        }
        if(!validate_http2_trailers(trailing))return std::unexpected(Http2ResponseError{Code::invalid_header});
        // Only static name indexes and never-indexed literals are used for
        // delayed trailers, so encoding them cannot change connection state.
        hpack::Encoder literal_encoder;
        literal_encoder.use_huffman();
        auto encoded=literal_encoder.encode(trailing);
        if(!encoded)return std::unexpected(Http2ResponseError{Code::hpack,encoded.error()});
        trailers=std::move(*encoded);
    }
    // Copy the body before changing the connection's compression state.
    auto body = response.body;
    auto block = encoder_.encode(*fields);
    if (!block) return std::unexpected(Http2ResponseError{Code::hpack, block.error()});
    bool declared_empty_stream = false;
    if (response.stream) {
        const auto length = Http2ResponseLength::create(response, {});
        declared_empty_stream = length && length->declared_length() == 0;
    }
    return Http2ResponseSendPlan(stream_id, frame_size, std::move(*block), std::move(body),
        response.stream, std::move(trailers), max_stream_bytes, declared_empty_stream);
}

} // namespace cx::http
