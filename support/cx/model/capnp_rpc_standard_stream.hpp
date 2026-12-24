// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "capnp_rpc_wire_contract.hpp"
#include <cx/core/stream.hpp>
#include <istream>
#include <ostream>

namespace cx::model::capnp::rpc::standard {

// Synchronous, borrowed, unpacked transport. Keep this object alive across
// messages so that bytes belonging to subsequent frames remain buffered.
// The caller owns the endpoints and synchronizes access to the transport.
class StandardStream {
    using ReadFn = wire::Result<io::Read> (*)(void*, ::cx::MutableBytes);
    using WriteFn = wire::Result<std::size_t> (*)(void*, ::cx::Bytes);
    void* reader_;
    void* writer_;
    ReadFn read_;
    WriteFn write_;
    wire::Limits limits_;
    wire::FrameDecoder decoder_;
    bool eof_ = false;
    bool read_failed_ = false;
    bool write_failed_ = false;

    template<class R>
    static wire::Result<io::Read> read_core(void* endpoint, ::cx::MutableBytes bytes) {
        auto result = static_cast<R*>(endpoint)->read_some(bytes);
        if (!result)
            return std::unexpected(wire::Error{wire::ErrorCode::io_error, {}, "Stream read failed"});
        return io::Read{result->count, result->eof};
    }
    template<class W>
    static wire::Result<std::size_t> write_core(void* endpoint, ::cx::Bytes bytes) {
        auto result = static_cast<W*>(endpoint)->write_some(bytes);
        if (!result)
            return std::unexpected(wire::Error{wire::ErrorCode::io_error, {}, "Stream write failed"});
        return *result;
    }
    static wire::Result<io::Read> read_standard(void*, ::cx::MutableBytes);
    static wire::Result<std::size_t> write_standard(void*, ::cx::Bytes);
public:
    StandardStream(std::istream& input, std::ostream& output, wire::Limits limits = {});

    // Core endpoints implement read_some(MutableBytes) and write_some(Bytes)
    // with the result contracts defined in cx/core/stream.hpp.
    template<class R, class W>
        requires requires(R& r, W& w, ::cx::MutableBytes dst, ::cx::Bytes src) {
            r.read_some(dst)->count;
            r.read_some(dst)->eof;
            *w.write_some(src);
        }
    StandardStream(R& input, W& output, wire::Limits limits = {})
        : reader_(&input), writer_(&output), read_(&read_core<R>), write_(&write_core<W>),
          limits_(limits), decoder_(false, limits) {}

    template<class S>
        requires requires(S& s, ::cx::MutableBytes dst, ::cx::Bytes src) {
            s.read_some(dst)->count;
            s.write_some(src);
        }
    explicit StandardStream(S& stream, wire::Limits limits = {})
        : StandardStream(stream, stream, limits) {}

    StandardStream(const StandardStream&) = delete;
    StandardStream& operator=(const StandardStream&) = delete;

    // An empty optional denotes clean EOF between frames. A partial frame at
    // EOF is an error. After a read error the receive side cannot be resumed.
    wire::Result<std::optional<Message>> next();
    // A failed write may have emitted a prefix. Subsequent sends are rejected.
    wire::Result<void> send(const Message& message);
};
} // namespace cx::model::capnp::rpc::standard
