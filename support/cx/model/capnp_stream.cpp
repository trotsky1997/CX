// SPDX-License-Identifier: Apache-2.0
#include "capnp_stream.hpp"
#include <array>
#include <algorithm>
#include <limits>
namespace cx::model::capnp::stream_impl {
wire::Result<std::optional<::cx::Buffer>> StreamReader::next() {
    for (;;) {
        auto message=decoder_.next();
        if (!message) return std::unexpected(message.error());
        if (*message || eof_) return std::move(*message);
        char byte=0;
        try {
            if (stream_->get(byte)) {
                const std::array chunk{static_cast<std::byte>(static_cast<unsigned char>(byte))};
                auto fed=decoder_.feed(chunk);
                if (!fed) return std::unexpected(fed.error());
                continue;
            }
        } catch (const std::ios_base::failure&) {
            if (!stream_->eof()) return std::unexpected(wire::Error{wire::ErrorCode::io_error,{},"Input stream failed before message completion"});
        }
        if (stream_->bad() || !stream_->eof())
            return std::unexpected(wire::Error{wire::ErrorCode::io_error,{},"Input stream failed before message completion"});
        eof_=true;
        auto finished=decoder_.finish_input();
        if (!finished) return std::unexpected(finished.error());
    }
}
wire::Result<void> write_message(std::ostream& output, ::cx::Bytes input, bool packed, wire::Limits limits) {
    auto frame=wire::Reader::parse(input,limits);
    if (!frame) return std::unexpected(frame.error());
    ::cx::Buffer encoded;
    if (packed) {
        auto result=wire::pack(input,limits);
        if (!result) return std::unexpected(result.error());
        encoded=std::move(*result); input=encoded.bytes();
    }
    try {
        std::size_t offset=0;
        while (offset<input.size()) {
            const auto count=std::min(input.size()-offset,static_cast<std::size_t>(std::numeric_limits<std::streamsize>::max()));
            output.write(reinterpret_cast<const char*>(input.data()+offset),static_cast<std::streamsize>(count));
            if (!output) return std::unexpected(wire::Error{wire::ErrorCode::io_error,{0,0,offset},"Output stream did not accept the complete message"});
            offset+=count;
        }
    } catch (const std::ios_base::failure&) {
        return std::unexpected(wire::Error{wire::ErrorCode::io_error,{},"Output stream failed while writing the message"});
    }
    return {};
}
} // namespace cx::model::capnp::stream_impl
