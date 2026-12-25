// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/model/capnp_model.hpp>
#include <cx/model/capnp_stream.hpp>
#include <optional>
#include <variant>
#include <utility>

namespace cx::model::capnp::bound_stream_impl {
namespace binding=::cx::model::capnp::binding_impl;
namespace wire=::cx::model::capnp::impl;
using BoundStreamError=std::variant<wire::Error,::cx::model::impl::validation_error>;
template<class T> using BoundStreamResult=std::expected<T,BoundStreamError>;

// The frame decoder owns its partial stream state. Returned models are owning
// values so the next frame and the source stream can be released independently.
template<binding::BoundModel T>
class BoundStreamReader {
    ::cx::model::capnp::stream_impl::StreamReader reader_;
    binding::CodecOptions options_;
    std::size_t complete_frames_=0, rejected_frames_=0;
public:
    explicit BoundStreamReader(std::istream& input,binding::CodecOptions options={})
        : reader_(input,options.packed,options.wire),options_(options) {
        options_.packed=false;
    }
    BoundStreamResult<std::optional<T>> next() {
        auto frame=reader_.next();
        if(!frame) return std::unexpected(BoundStreamError{std::move(frame.error())});
        if(!*frame) return std::optional<T>{};
        ++complete_frames_;
        auto decoded=binding::decode_model<T>((*frame)->bytes(),options_);
        if(!decoded) {
            ++rejected_frames_;
            return std::unexpected(BoundStreamError{std::move(decoded.error())});
        }
        return std::optional<T>(std::in_place,std::move(*decoded));
    }
    // Complete transport frames and typed decode results are intentionally
    // distinct; EOF and transport errors do not increment either count.
    std::size_t complete_frames() const noexcept {return complete_frames_;}
    std::size_t decoded_models() const noexcept {return complete_frames_-rejected_frames_;}
    std::size_t rejected_frames() const noexcept {return rejected_frames_;}
};

template<binding::BoundModel T>
BoundStreamResult<void> write_bound_message(std::ostream& output,const T& value,
                                           binding::CodecOptions options={}) {
    const bool packed=options.packed;
    options.packed=false;
    auto encoded=binding::encode_model(value,options);
    if(!encoded) return std::unexpected(BoundStreamError{std::move(encoded.error())});
    auto written=::cx::model::capnp::stream_impl::write_message(output,encoded->bytes(),packed,options.wire);
    if(!written) return std::unexpected(BoundStreamError{std::move(written.error())});
    return {};
}
} // namespace cx::model::capnp::bound_stream_impl

#ifndef CX_MODEL_CAPNP_BOUND_STREAM_BUILDING_MODULE
namespace cx::model::capnp {
using bound_stream_impl::BoundStreamError;
using bound_stream_impl::BoundStreamResult;
using bound_stream_impl::BoundStreamReader;
using bound_stream_impl::write_bound_message;
}
#endif
