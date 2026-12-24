// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "capnp.hpp"
#include <istream>
#include <ostream>
namespace cx::model::capnp::stream_impl {
namespace wire=::cx::model::capnp::impl;
// The caller owns the standard stream. Buffered packed runs may span frames;
// retain this object while reading a sequence rather than reconstructing it per frame.
class StreamReader {
    std::istream* stream_;
    wire::FrameDecoder decoder_;
    bool eof_=false;
public:
    explicit StreamReader(std::istream& input, bool packed=false, wire::Limits limits={})
        : stream_(&input), decoder_(packed,limits) {}
    wire::Result<std::optional<::cx::Buffer>> next();
};
wire::Result<void> write_message(std::ostream& output, ::cx::Bytes unpacked,
                                 bool packed=false, wire::Limits limits={});
} // namespace cx::model::capnp::stream_impl
#ifndef CX_MODEL_CAPNP_STREAM_BUILDING_MODULE
namespace cx::model::capnp {
using stream_impl::StreamReader;
using stream_impl::write_message;
}
#endif
