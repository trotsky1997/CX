// SPDX-License-Identifier: Apache-2.0
#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <vector>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <utility>
#include <iostream>
#ifdef CX_CORE_MODULE_SIDE
import cx.core;
#else
#include <cx/core.hpp>
#endif

namespace {
using namespace cx::io;
using cx::Result;
using cx::Bytes;
using cx::MutableBytes;

struct Reader {
    std::vector<std::byte> data;
    std::size_t position = 0;
    std::size_t calls = 0;
    bool fail_next = false;
    bool stall_next = false;
    bool invalid_next = false;

    Result<Read, int> read_some(MutableBytes out) {
        ++calls;
        if (fail_next) {
            fail_next = false;
            return std::unexpected(7);
        }
        if (stall_next) {
            stall_next = false;
            return Read{0, false};
        }
        if (invalid_next) {
            invalid_next = false;
            return Read{out.size() + 1, false};
        }
        const auto n = std::min(out.size(), data.size() - position);
        std::copy_n(data.begin() + position, n, out.begin());
        position += n;
        return Read{n, position == data.size()};
    }
};

struct Writer {
    std::vector<std::byte> data;
    std::size_t chunk = 2;
    std::size_t calls = 0;
    std::size_t fail_at = 0;
    bool stall_next = false;
    bool invalid_next = false;

    Result<std::size_t, int> write_some(Bytes in) {
        ++calls;
        if (calls == fail_at) return std::unexpected(9);
        if (stall_next) {
            stall_next = false;
            return std::size_t{0};
        }
        if (invalid_next) {
            invalid_next = false;
            return in.size() + 1;
        }
        const auto n = std::min(chunk, in.size());
        data.insert(data.end(), in.begin(), in.begin() + n);
        return n;
    }
};

std::vector<std::byte> sample() {
    return {std::byte{1}, std::byte{2}, std::byte{3}, std::byte{4},
            std::byte{5}, std::byte{6}, std::byte{7}};
}

void short_writes_and_resume() {
    Reader reader{sample()};
    Writer first, second, third;
    first.chunk = 1;
    second.chunk = 2;
    second.fail_at = 2;
    third.chunk = 3;
    std::array<Writer *, 3> writers{&first, &second, &third};
    std::array<std::byte, 4> scratch{};
    TransferTee<Reader, Writer> session(reader, writers, scratch);
    auto failed = session.pump();
    assert(!failed);
    assert(failed.error().reason == CopyFailure::writer_error);
    assert(failed.error().destination == 1);
    assert(failed.error().writerCause == 9);
    assert(failed.error().progressKnown);
    assert(failed.error().consumed == 4);
    assert((failed.error().committed == std::vector<std::uint64_t>{4, 2, 0}));
    assert(reader.position == 4);
    auto done = session.pump();
    assert(done);
    assert(done->completion == TransferCompletion::eof);
    assert(done->consumed == 7);
    assert((done->committed == std::vector<std::uint64_t>{7, 7, 7}));
    assert(first.data == reader.data && second.data == reader.data && third.data == reader.data);
    const auto calls = reader.calls + first.calls + second.calls + third.calls;
    assert(session.pump());
    assert(calls == reader.calls + first.calls + second.calls + third.calls);
}

void destination_list_and_report_ownership() {
    Reader reader{sample()};
    Writer first, second, untouched;
    first.chunk = 4;
    second.chunk = 2;
    second.fail_at = 2;
    std::array<Writer *, 2> writers{&first, &second};
    std::array<std::byte, 4> scratch{};
    TransferTee<Reader, Writer> session(reader, writers, scratch, TransferOptions{{}, 7});
    // The pointer list is copied at construction; modifying the caller's list
    // does not change borrowed destinations or their order.
    writers = {&untouched, &first};
    auto live = session.committed();
    assert(live.size() == 2 && live[0] == 0 && live[1] == 0);
    const auto failed = session.pump();
    assert(!failed && failed.error().destination == 1);
    assert(failed.error().consumed == 4);
    assert((failed.error().committed == std::vector<std::uint64_t>{4, 2}));
    assert(live[0] == 4 && live[1] == 2);
    const auto complete = session.pump();
    assert(complete && complete->completion == TransferCompletion::exact);
    assert((complete->committed == std::vector<std::uint64_t>{7, 7}));
    assert(live[0] == 7 && live[1] == 7);
    // Error results own historical count snapshots independently of live view.
    assert((failed.error().committed == std::vector<std::uint64_t>{4, 2}));
    assert(first.data == reader.data && second.data == reader.data);
    assert(untouched.calls == 0 && untouched.data.empty());
    assert(session.pump()->committed == complete->committed);
}

void bounds_and_eof() {
    std::array<std::byte, 3> scratch{};
    Reader reader{sample()};
    Writer writer;
    std::array<Writer *, 1> writers{&writer};
    TransferTee<Reader, Writer> limited(reader, writers, scratch, TransferOptions{4, {}});
    auto result = limited.pump();
    assert(result && result->completion == TransferCompletion::limit);
    assert(reader.position == 4 && writer.data.size() == 4);

    Reader short_reader{sample()};
    Writer short_writer;
    std::array<Writer *, 1> short_writers{&short_writer};
    TransferTee<Reader, Writer> exact(short_reader, short_writers, scratch, TransferOptions{{}, 8});
    auto short_result = exact.pump();
    assert(!short_result && short_result.error().reason == CopyFailure::end_of_stream);
    assert(short_result.error().committed[0] == 7);
    const auto calls = short_reader.calls;
    assert(!exact.pump());
    assert(short_reader.calls == calls);

    Reader empty_reader{sample()};
    Writer empty_writer;
    std::array<Writer *, 1> empty_writers{&empty_writer};
    TransferTee<Reader, Writer> zero(empty_reader, empty_writers, MutableBytes{}, TransferOptions{{}, 0});
    auto zero_result = zero.pump();
    assert(zero_result && zero_result->completion == TransferCompletion::exact);
    assert(empty_reader.calls == 0 && empty_writer.calls == 0);
}

void retry_read_and_stall() {
    Reader reader{sample()};
    reader.fail_next = true;
    Writer writer;
    std::array<Writer *, 1> writers{&writer};
    std::array<std::byte, 4> scratch{};
    TransferTee<Reader, Writer> session(reader, writers, scratch);
    auto error = session.pump();
    assert(!error && error.error().reason == CopyFailure::reader_error);
    assert(error.error().readerCause == 7);
    reader.stall_next = true;
    auto stalled = session.pump();
    assert(!stalled && stalled.error().reason == CopyFailure::no_progress);
    writer.stall_next = true;
    auto write_stalled = session.pump();
    assert(!write_stalled && write_stalled.error().destination == 0);
    assert(write_stalled.error().consumed == 4 && write_stalled.error().committed[0] == 0);
    auto done = session.pump();
    assert(done && writer.data == reader.data);
}

void invalid_counts_stop() {
    Reader reader{sample()};
    Writer writer;
    writer.invalid_next = true;
    std::array<Writer *, 1> writers{&writer};
    std::array<std::byte, 4> scratch{};
    TransferTee<Reader, Writer> session(reader, writers, scratch);
    auto error = session.pump();
    assert(!error && error.error().reason == CopyFailure::invalid_write_count);
    assert(!error.error().progressKnown);
    const auto calls = writer.calls;
    assert(!session.pump());
    assert(writer.calls == calls);

    Reader bad_reader{sample()};
    bad_reader.invalid_next = true;
    Writer untouched;
    std::array<Writer *, 1> other{&untouched};
    TransferTee<Reader, Writer> bad(bad_reader, other, scratch);
    auto read_error = bad.pump();
    assert(!read_error && read_error.error().reason == CopyFailure::invalid_read_count);
    assert(!read_error.error().progressKnown && untouched.calls == 0);
}

void invalid_options() {
    Reader reader{sample()};
    Writer writer;
    std::array<Writer *, 2> duplicates{&writer, &writer};
    std::array<std::byte, 2> scratch{};
    TransferTee<Reader, Writer> duplicate(reader, duplicates, scratch);
    auto error = duplicate.pump();
    assert(!error && error.error().reason == CopyFailure::invalid_options);
    assert(reader.calls == 0);
    std::array<Writer *, 1> writers{&writer};
    TransferTee<Reader, Writer> conflicting(reader, writers, scratch, TransferOptions{1, 1});
    auto options = conflicting.pump();
    assert(!options && options.error().reason == CopyFailure::invalid_options);
    TransferTee<Reader, Writer> no_scratch(reader, writers, MutableBytes{});
    auto empty = no_scratch.pump();
    assert(!empty && empty.error().reason == CopyFailure::empty_scratch);
}
void retained_second_block_terminal_probe() {
    auto snapshots=[] {
        Reader reader{sample()};
        Writer first, second, third;
        first.chunk=4;
        second.chunk=2;
        second.fail_at=4; // fourth actual write, second block after two bytes
        third.chunk=4;
        std::array<Writer*,3> writers{&first,&second,&third};
        std::array<std::byte,4> scratch{};
        TransferTee<Reader,Writer> session(reader,writers,scratch);
        auto known=session.pump();
        assert(!known && known.error().reason==CopyFailure::writer_error &&
               known.error().progressKnown && known.error().destination==1 &&
               known.error().writerCause==9);
        assert(known.error().consumed==7);
        assert((known.error().committed==std::vector<std::uint64_t>{7,6,4}));
        assert(reader.calls==2 && first.calls==2 && second.calls==4 && third.calls==1);
        third.invalid_next=true;
        auto terminal=session.pump();
        assert(!terminal && terminal.error().reason==CopyFailure::invalid_write_count &&
               !terminal.error().progressKnown && terminal.error().destination==2);
        assert(terminal.error().consumed==7);
        assert((terminal.error().committed==std::vector<std::uint64_t>{7,7,4}));
        assert(reader.calls==2 && first.calls==2 && second.calls==5 && third.calls==2);
        assert(first.data==reader.data && second.data==reader.data);
        assert(third.data==std::vector<std::byte>(reader.data.begin(),reader.data.begin()+4));
        auto repeated=session.pump();
        assert(!repeated && repeated.error().reason==terminal.error().reason &&
               repeated.error().destination==terminal.error().destination &&
               !repeated.error().progressKnown &&
               repeated.error().committed==terminal.error().committed);
        assert(reader.calls==2 && first.calls==2 && second.calls==5 && third.calls==2);
        std::cout << "TRACE tee second_block consumed=" << terminal.error().consumed
                  << " read_calls=" << reader.calls << " writer_calls=" << first.calls
                  << "," << second.calls << "," << third.calls
                  << " known_offsets=7,6,4 terminal_offsets=7,7,4 terminal_known="
                  << terminal.error().progressKnown << " repeated_calls=0\n";
        return std::pair{std::move(known.error()),std::move(terminal.error())};
    }();
    // Snapshot data remains readable after every borrowed endpoint/session
    // and scratch block have been destroyed.
    assert((snapshots.first.committed==std::vector<std::uint64_t>{7,6,4}));
    assert((snapshots.second.committed==std::vector<std::uint64_t>{7,7,4}));
    assert(snapshots.first.writerCause==9 && snapshots.second.destination==2);
    std::cout << "TRACE tee owning_snapshots=2 retained_prefixes=7,6,4/7,7,4\n";
}
} // namespace

int main() {
    short_writes_and_resume();
    destination_list_and_report_ownership();
    bounds_and_eof();
    retry_read_and_stall();
    invalid_counts_stop();
    invalid_options();
    retained_second_block_terminal_probe();
}
