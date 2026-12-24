// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "shared_event_stream.hpp"
#include <cx/model/capnp_model.hpp>
#include <algorithm>
namespace cx::ipc {

template<cx::model::capnp::binding_impl::BoundModel T>
EventCodec<T> capnp_event_codec(cx::model::capnp::binding_impl::CodecOptions options = {}) {
    namespace binding=cx::model::capnp::binding_impl;
    return {EventEncoding::capnp,
        [options](const T& value,std::size_t limit)->std::expected<cx::Buffer,std::string>{
            auto settings=options;
            settings.model.max_bytes=std::min(settings.model.max_bytes,limit);
            settings.wire.max_message_bytes=std::min(settings.wire.max_message_bytes,limit);
            auto encoded=binding::encode_model(value,settings);
            if(!encoded)return std::unexpected(encoded.error().json());
            if(encoded->size()>limit)return std::unexpected(std::string("Cap'n Proto event exceeds limit"));
            return std::move(*encoded);
        },
        [options](cx::Bytes bytes,std::size_t limit)->std::expected<T,std::string>{
            if(bytes.size()>limit)return std::unexpected(std::string("Cap'n Proto event exceeds limit"));
            auto settings=options;
            settings.model.max_bytes=std::min(settings.model.max_bytes,limit);
            settings.wire.max_message_bytes=std::min(settings.wire.max_message_bytes,limit);
            auto value=binding::decode_model<T>(bytes,settings);
            if(!value)return std::unexpected(value.error().json());
            return std::move(*value);
        }};
}
}
