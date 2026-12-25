// SPDX-License-Identifier: Apache-2.0

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <expected>
#include <limits>
#include <variant>
#include <vector>

#include <iostream>
#ifdef CX_CORE_MODULE_SIDE
import cx.core;
#else
#include <cx/core.hpp>
#endif

namespace {
using namespace cx::io;
using cx::Result;
using cx::MutableBytes;
using cx::Bytes;

struct MemoryReader {
    std::array<std::byte, 7> data{std::byte{1}, std::byte{2}, std::byte{3},
                                 std::byte{4}, std::byte{5}, std::byte{6}, std::byte{7}};
    std::size_t pos = 0;
    std::size_t chunk = 3;
    std::size_t fail_at = std::numeric_limits<std::size_t>::max();
    bool invalid = false;
    bool stalled = false;

    Result<Read, int> read_some(MutableBytes dest) {
        if (pos == fail_at) return std::unexpected(11);
        if (invalid) return Read{dest.size() + 1, false};
        if (stalled) return Read{0, false};
        const auto n = std::min({dest.size(), chunk, data.size() - pos, fail_at - pos});
        std::copy_n(data.begin() + pos, n, dest.begin());
        pos += n;
        return Read{n, pos == data.size()};
    }
};

struct MemoryWriter {
    std::vector<std::byte> data;
    std::size_t chunk = 2;
    std::size_t fail_at = std::numeric_limits<std::size_t>::max();
    bool invalid = false;
    bool stalled = false;

    Result<std::size_t, int> write_some(Bytes src) {
        if (data.size() == fail_at) return std::unexpected(22);
        if (invalid) return src.size() + 1;
        if (stalled) return std::size_t{0};
        const auto n = std::min({src.size(), chunk, fail_at - data.size()});
        data.insert(data.end(), src.begin(), src.begin() + n);
        return n;
    }
};

void short_transfers() {
    MemoryReader reader;
    MemoryWriter writer;
    std::array<std::byte, 4> scratch{};
    std::vector<TransferProgress> events;
    auto result = transfer_with_progress(reader, writer, scratch, [&](TransferProgress p) {
        assert(p.accepted == writer.data.size());
        assert(p.consumed == reader.pos);
        events.push_back(p);
        return true;
    });
    assert(result && result->completion == TransferCompletion::eof);
    assert(result->consumed == 7 && result->accepted == 7);
    assert(std::equal(writer.data.begin(), writer.data.end(), reader.data.begin(), reader.data.end()));
    assert(events.size() == 5);
    assert(events[0].consumed == 3 && events[0].accepted == 2);
    assert(events[1].consumed == 3 && events[1].accepted == 3);
    assert(events.back().accepted == 7);
}

void bounds_and_eof() {
    std::array<std::byte, 4> scratch{};
    auto keep = [](TransferProgress) { return true; };
    {
        MemoryReader r;
        MemoryWriter w;
        auto s = transfer_with_progress(r, w, scratch, keep, TransferOptions{4, {}});
        assert(s && s->completion == TransferCompletion::limit && s->accepted == 4);
        assert(r.pos == 4 && w.data.size() == 4);
    }
    {
        MemoryReader r;
        MemoryWriter w;
        auto s = transfer_with_progress(r, w, scratch, keep, TransferOptions{{}, 7});
        assert(s && s->completion == TransferCompletion::exact && s->accepted == 7);
    }
    {
        MemoryReader r;
        MemoryWriter w;
        auto s = transfer_with_progress(r, w, scratch, keep, TransferOptions{{}, 9});
        assert(!s);
        const auto &e = std::get<CopyError<int, int>>(s.error());
        assert(e.reason == CopyFailure::end_of_stream && e.consumed == 7 && e.accepted == 7);
        assert(e.progressKnown && e.pending == 0);
    }
    {
        MemoryReader r;
        MemoryWriter w;
        auto s = transfer_with_progress(r, w, MutableBytes{}, keep, TransferOptions{0, {}});
        assert(s && s->completion == TransferCompletion::limit && r.pos == 0);
        auto empty = transfer_with_progress(r, w, MutableBytes{}, keep);
        assert((!empty && std::get<CopyError<int, int>>(empty.error()).reason == CopyFailure::empty_scratch));
        auto invalid = transfer_with_progress(r, w, scratch, keep, TransferOptions{0, 0});
        assert(!invalid);
        assert((std::get<CopyError<int, int>>(invalid.error()).reason == CopyFailure::invalid_options));
    }
}

void endpoint_failures() {
    std::array<std::byte, 4> scratch{};
    auto keep = [](TransferProgress) { return true; };
    {
        MemoryReader r;
        MemoryWriter w;
        w.fail_at = 2;
        auto s = transfer_with_progress(r, w, scratch, keep);
        assert(!s);
        const auto &e = std::get<CopyError<int, int>>(s.error());
        assert(e.reason == CopyFailure::writer_error && e.writerCause == 22);
        assert(e.consumed == 3 && e.accepted == 2 && e.pending == 1 && e.progressKnown);
        assert(scratch[2] == std::byte{3});
    }
    {
        MemoryReader r;
        MemoryWriter w;
        r.fail_at = 3;
        auto s = transfer_with_progress(r, w, scratch, keep);
        assert(!s);
        const auto &e = std::get<CopyError<int, int>>(s.error());
        assert(e.reason == CopyFailure::reader_error && e.readerCause == 11);
        assert(e.consumed == 3 && e.accepted == 3 && e.pending == 0 && e.progressKnown);
    }
    for (bool invalid : {false, true}) {
        MemoryReader r;
        MemoryWriter w;
        w.invalid = invalid;
        w.stalled = !invalid;
        auto s = transfer_with_progress(r, w, scratch, keep);
        assert(!s);
        const auto &e = std::get<CopyError<int, int>>(s.error());
        assert(e.reason == (invalid ? CopyFailure::invalid_write_count : CopyFailure::no_progress));
        assert(e.consumed == 3 && e.accepted == 0 && e.pending == 3);
        assert(e.progressKnown == !invalid);
    }
    for (bool invalid : {false, true}) {
        MemoryReader r;
        MemoryWriter w;
        r.invalid = invalid;
        r.stalled = !invalid;
        auto s = transfer_with_progress(r, w, scratch, keep);
        assert(!s);
        const auto &e = std::get<CopyError<int, int>>(s.error());
        assert(e.reason == (invalid ? CopyFailure::invalid_read_count : CopyFailure::no_progress));
        assert(e.consumed == 0 && e.accepted == 0 && e.pending == 0);
        assert(e.progressKnown == !invalid);
    }
}

void cancellation() {
    MemoryReader r;
    MemoryWriter w;
    std::array<std::byte, 4> scratch{};
    int calls = 0;
    auto s = transfer_with_progress(r, w, scratch, [&](TransferProgress p) {
        ++calls;
        assert(p.consumed == 3 && p.accepted == 2);
        return false;
    });
    assert(!s && calls == 1);
    const auto &e = std::get<TransferCancelled>(s.error());
    assert(e.consumed == 3 && e.accepted == 2 && e.pending == 1);
    assert(r.pos == 3 && w.data.size() == 2 && scratch[2] == std::byte{3});
}
void cancellation_at_exact_boundary() {
    std::array<std::byte, 4> scratch{};
    {
        MemoryReader r;
        MemoryWriter w;
        int calls = 0;
        auto done = transfer_with_progress(r, w, scratch, [&](TransferProgress p) {
            ++calls;
            assert(p.consumed == 2 && p.accepted == 2);
            return true;
        }, TransferOptions{{}, 2});
        assert(done && done->completion == TransferCompletion::exact);
        assert(calls == 1 && r.pos == 2 && w.data.size() == 2);
    }
    {
        MemoryReader r;
        MemoryWriter w;
        int calls = 0;
        auto canceled = transfer_with_progress(r, w, scratch, [&](TransferProgress p) {
            ++calls;
            assert(p.consumed == 2 && p.accepted == 2);
            return false;
        }, TransferOptions{{}, 2});
        assert(!canceled && calls == 1);
        const auto& e = std::get<TransferCancelled>(canceled.error());
        assert(e.consumed == 2 && e.accepted == 2 && e.pending == 0);
        assert(r.pos == 2 && w.data.size() == 2);
        assert(std::equal(w.data.begin(), w.data.end(), r.data.begin()));
    }
    {
        MemoryReader r;
        MemoryWriter w;
        int calls = 0;
        auto empty = transfer_with_progress(r, w, MutableBytes{}, [&](TransferProgress) {
            ++calls;
            return false;
        }, TransferOptions{{}, 0});
        assert(empty && empty->completion == TransferCompletion::exact);
        assert(calls == 0 && r.pos == 0 && w.data.empty());
    }
}
// Observe real endpoint operations while delegating actual storage/cursors
// to the public SpanReader and SpanWriter, not the programmable test doubles.
struct ObservedReader {
    SpanReader endpoint;
    unsigned calls{};
    Result<Read,MemoryStreamError> read_some(MutableBytes dest) {
        ++calls; return endpoint.read_some(dest);
    }
};
struct ObservedWriter {
    SpanWriter endpoint;
    unsigned calls{};
    Result<std::size_t,MemoryStreamError> write_some(Bytes source) {
        ++calls; return endpoint.write_some(source);
    }
};
void real_span_instrumentation() {
    const std::array src{std::byte{1},std::byte{2},std::byte{3},std::byte{4},std::byte{5}};
    std::array<std::byte,4> scratch{};
    std::array<std::byte,2> short_dst{};
    ObservedReader reader{SpanReader(src)};
    ObservedWriter writer{SpanWriter(short_dst)};
    unsigned callbacks{};
    auto fail = transfer_with_progress(reader,writer,scratch,[&](TransferProgress p){
        ++callbacks;
        assert(p.consumed == reader.endpoint.position() && p.accepted == writer.endpoint.position());
        return true;
    });
    assert(!fail);
    const auto& e = std::get<CopyError<MemoryStreamError,MemoryStreamError>>(fail.error());
    assert(e.reason == CopyFailure::writer_error && e.writerCause == MemoryStreamError::no_space);
    assert(e.consumed==4 && e.accepted==2 && e.pending==2 && e.progressKnown);
    assert(reader.calls==1 && writer.calls==2 && callbacks==1);
    assert(short_dst[0]==src[0] && short_dst[1]==src[1] && scratch[2]==src[2] && scratch[3]==src[3]);
    // Caller explicitly owns/copies the outstanding suffix before reusing
    // scratch; continuation is not an implicit resume operation.
    std::array<std::byte,3> rest{};
    SpanWriter remaining(rest);
    auto tail=remaining.write_some(Bytes(scratch).subspan(e.accepted,e.pending));
    assert(tail && *tail == 2);
    auto finish=transfer_with_progress(reader,remaining,scratch,[](TransferProgress){return true;});
    assert(finish && finish->completion==TransferCompletion::eof && finish->accepted==1);
    assert(reader.calls==2 && remaining.position()==3);
    assert(rest[0]==src[2] && rest[1]==src[3] && rest[2]==src[4]);

    std::array<std::byte,5> full{};
    ObservedReader cancel_reader{SpanReader(src)};
    ObservedWriter cancel_writer{SpanWriter(full)};
    auto cancel = transfer_with_progress(cancel_reader,cancel_writer,scratch,
        [](TransferProgress p){assert(p.consumed==4 && p.accepted==4); return false;});
    assert(!cancel && cancel_reader.calls==1 && cancel_writer.calls==1);
    const auto &c = std::get<TransferCancelled>(cancel.error());
    assert(c.pending==0 && c.consumed==4 && c.accepted==4 && cancel_reader.endpoint.remaining()==1);
    std::cout << "TRACE SpanReader/Writer no_space reads=1 writes=2 callbacks=" << callbacks
              << " pending=" << e.pending << " recovered=" << remaining.position()
              << " cancel reads=" << cancel_reader.calls << " writes=" << cancel_writer.calls << '\n';
}

} // namespace

int main() {
    short_transfers();
    bounds_and_eof();
    endpoint_failures();
    cancellation();
    cancellation_at_exact_boundary();
    real_span_instrumentation();
}
