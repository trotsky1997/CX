// SPDX-License-Identifier: Apache-2.0
#include <cx/core/memory_stream.hpp>
#include <cx/core/owned_line_stream.hpp>
#include <cx/core/transfer_session.hpp>
#include <cx/test/runner_main.hpp>
#include <cx/test/unit.hpp>

#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <iostream>
#include <optional>
#include <stop_token>
#include <string_view>
#include <utility>
#include <vector>

namespace {

[[nodiscard]] std::vector<std::byte> to_bytes(std::string_view text) {
    std::vector<std::byte> out;
    out.reserve(text.size());
    for (const char ch : text) {
        out.push_back(static_cast<std::byte>(static_cast<unsigned char>(ch)));
    }
    return out;
}

[[nodiscard]] bool bytes_equal(cx::Bytes actual, std::string_view expected) noexcept {
    if (actual.size() != expected.size()) {
        return false;
    }
    for (std::size_t i = 0; i < expected.size(); ++i) {
        if (actual[i] != static_cast<std::byte>(static_cast<unsigned char>(expected[i]))) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] bool slice_equals(const cx::OwnedTextSlice &slice,
                                std::string_view expected) {
    return slice.utf8() == expected;
}

enum class TestStreamFault : std::uint8_t {
    read_failed,
    write_failed,
};

// In-memory reader that caps each read_some() to max_chunk bytes and can
// inject a single read_failed or a zero-byte non-EOF no-progress response.
class ChunkedFaultReader {
    cx::Bytes source_;
    std::size_t pos_ = 0;
    std::size_t max_chunk_;
    std::optional<std::size_t> fail_on_call_;
    std::size_t calls_ = 0;
    bool return_no_progress_ = false;

  public:
    ChunkedFaultReader(cx::Bytes source, std::size_t max_chunk,
                       std::optional<std::size_t> fail_on_call = std::nullopt,
                       bool return_no_progress = false) noexcept
        : source_(source), max_chunk_(max_chunk), fail_on_call_(fail_on_call),
          return_no_progress_(return_no_progress) {}

    [[nodiscard]] std::size_t calls() const noexcept { return calls_; }
    [[nodiscard]] std::size_t position() const noexcept { return pos_; }

    [[nodiscard]] cx::Result<cx::io::Read, TestStreamFault>
    read_some(cx::MutableBytes destination) noexcept {
        ++calls_;
        if (fail_on_call_ && calls_ == *fail_on_call_) {
            return std::unexpected(TestStreamFault::read_failed);
        }
        if (return_no_progress_) {
            return cx::io::Read{0, false};
        }
        if (destination.empty()) {
            return cx::io::Read{0, false};
        }
        const std::size_t avail = source_.size() - pos_;
        if (avail == 0) {
            return cx::io::Read{0, true};
        }
        std::size_t count = destination.size() < avail ? destination.size() : avail;
        if (max_chunk_ < count) {
            count = max_chunk_;
        }
        for (std::size_t i = 0; i < count; ++i) {
            destination[i] = source_[pos_ + i];
        }
        pos_ += count;
        return cx::io::Read{count, pos_ == source_.size()};
    }
};

// In-memory writer that caps each write_some() to max_chunk bytes and can
// inject a single write_failed or a zero-byte no-progress response.
class ChunkedFaultWriter {
    cx::MutableBytes destination_;
    std::size_t pos_ = 0;
    std::size_t max_chunk_;
    std::optional<std::size_t> fail_on_call_;
    std::size_t calls_ = 0;
    bool return_zero_ = false;

  public:
    ChunkedFaultWriter(cx::MutableBytes destination, std::size_t max_chunk,
                       std::optional<std::size_t> fail_on_call = std::nullopt,
                       bool return_zero = false) noexcept
        : destination_(destination), max_chunk_(max_chunk), fail_on_call_(fail_on_call),
          return_zero_(return_zero) {}

    [[nodiscard]] std::size_t calls() const noexcept { return calls_; }
    [[nodiscard]] std::size_t position() const noexcept { return pos_; }

    [[nodiscard]] cx::Result<std::size_t, TestStreamFault>
    write_some(cx::Bytes source) noexcept {
        ++calls_;
        if (fail_on_call_ && calls_ == *fail_on_call_) {
            return std::unexpected(TestStreamFault::write_failed);
        }
        if (return_zero_) {
            return std::size_t{0};
        }
        if (source.empty()) {
            return std::size_t{0};
        }
        const std::size_t avail = destination_.size() - pos_;
        if (avail == 0) {
            return std::unexpected(TestStreamFault::write_failed);
        }
        std::size_t count = source.size() < avail ? source.size() : avail;
        if (max_chunk_ < count) {
            count = max_chunk_;
        }
        for (std::size_t i = 0; i < count; ++i) {
            destination_[pos_ + i] = source[i];
        }
        pos_ += count;
        return count;
    }
};

CX_TEST("core_io", "span_reader_and_writer_partial_and_error") {
    const auto input = to_bytes("hello");
    cx::io::SpanReader reader(cx::Bytes{input});

    std::array<std::byte, 10> scratch{};
    auto zero_read = reader.read_some(cx::MutableBytes{scratch}.first(0));
    CX_REQUIRE(zero_read);
    CX_CHECK(zero_read->count == 0);
    CX_CHECK(!zero_read->eof);
    CX_CHECK(reader.position() == 0);
    CX_CHECK(reader.remaining() == 5);

    auto head = reader.read_some(cx::MutableBytes{scratch}.first(2));
    CX_REQUIRE(head);
    CX_CHECK(head->count == 2);
    CX_CHECK(!head->eof);
    CX_CHECK(reader.position() == 2);
    CX_CHECK(reader.remaining() == 3);
    CX_CHECK(bytes_equal(cx::Bytes{scratch}.first(2), "he"));

    auto tail = reader.read_some(cx::MutableBytes{scratch});
    CX_REQUIRE(tail);
    CX_CHECK(tail->count == 3);
    CX_CHECK(tail->eof);
    CX_CHECK(reader.position() == 5);
    CX_CHECK(reader.remaining() == 0);
    CX_CHECK(bytes_equal(cx::Bytes{scratch}.first(3), "llo"));

    auto at_eof = reader.read_some(cx::MutableBytes{scratch}.first(2));
    CX_REQUIRE(at_eof);
    CX_CHECK(at_eof->count == 0);
    CX_CHECK(at_eof->eof);

    std::array<std::byte, 4> sink{};
    cx::io::SpanWriter writer(cx::MutableBytes{sink});

    auto zero_write = writer.write_some(cx::Bytes{});
    CX_REQUIRE(zero_write);
    CX_CHECK(*zero_write == 0);
    CX_CHECK(writer.position() == 0);
    CX_CHECK(writer.remaining() == 4);

    const auto part1 = to_bytes("ab");
    auto w1 = writer.write_some(cx::Bytes{part1});
    CX_REQUIRE(w1);
    CX_CHECK(*w1 == 2);
    CX_CHECK(writer.position() == 2);
    CX_CHECK(writer.remaining() == 2);

    const auto part2 = to_bytes("cdef");
    auto w2 = writer.write_some(cx::Bytes{part2});
    CX_REQUIRE(w2);
    CX_CHECK(*w2 == 2);
    CX_CHECK(writer.position() == 4);
    CX_CHECK(writer.remaining() == 0);
    CX_CHECK(bytes_equal(cx::Bytes{sink}, "abcd"));

    auto empty_at_full = writer.write_some(cx::Bytes{});
    CX_REQUIRE(empty_at_full);
    CX_CHECK(*empty_at_full == 0);

    const auto extra = to_bytes("x");
    auto full_fail = writer.write_some(cx::Bytes{extra});
    CX_REQUIRE(!full_fail);
    CX_CHECK(full_fail.error() == cx::io::MemoryStreamError::no_space);
    CX_CHECK(cx::io::error_code(full_fail.error()) == "cx.io.no_space");
    std::cout<<"read:"<<zero_read->count<<","<<head->count<<","<<tail->count<<","<<at_eof->count
             <<";write:"<<*zero_write<<","<<*w1<<","<<*w2<<","<<*empty_at_full
             <<";sink:";
    std::cout.write(reinterpret_cast<const char*>(sink.data()),sink.size());
    std::cout<<";error:"<<cx::io::error_code(full_fail.error())<<";";
}

CX_TEST("core_io", "owned_line_stream_partial_reads_crlf_and_independent_ownership") {
    cx::io::OwnedLineStreamOptions options{};
    options.line.buffer_bytes = 3; // Forces CR/LF and lines to split across reads.
    options.line.strip_cr_before_lf = true;
    options.allow_final_incomplete_line = true;

    std::optional<cx::io::OwnedLine> detached_first;
    {
        auto input = to_bytes("alpha\r\nbeta\ngamma");
        cx::io::SpanReader reader(cx::Bytes{input});
        cx::io::OwnedLineStream stream(reader, options);

        auto l1 = stream.next();
        CX_REQUIRE(l1);
        CX_REQUIRE(*l1);
        CX_CHECK((*l1)->source_offset == 0);
        CX_CHECK((*l1)->line_number == 1);
        CX_CHECK((*l1)->terminated);
        CX_CHECK(slice_equals((*l1)->text, "alpha"));
        std::cout<<(*l1)->line_number<<":"<<(*l1)->source_offset<<":"<<(*l1)->terminated<<":"<<(*l1)->text.utf8()<<";";
        detached_first = std::move(*l1);

        auto l2 = stream.next();
        CX_REQUIRE(l2);
        CX_REQUIRE(*l2);
        CX_CHECK((*l2)->source_offset == 7);
        CX_CHECK((*l2)->line_number == 2);
        CX_CHECK((*l2)->terminated);
        CX_CHECK(slice_equals((*l2)->text, "beta"));
        std::cout<<(*l2)->line_number<<":"<<(*l2)->source_offset<<":"<<(*l2)->terminated<<":"<<(*l2)->text.utf8()<<";";

        auto l3 = stream.next();
        CX_REQUIRE(l3);
        CX_REQUIRE(*l3);
        CX_CHECK((*l3)->source_offset == 12);
        CX_CHECK((*l3)->line_number == 3);
        CX_CHECK(!(*l3)->terminated);
        CX_CHECK(slice_equals((*l3)->text, "gamma"));
        std::cout<<(*l3)->line_number<<":"<<(*l3)->source_offset<<":"<<(*l3)->terminated<<":"<<(*l3)->text.utf8()<<";";

        auto end = stream.next();
        CX_REQUIRE(end);
        CX_CHECK(!end->has_value());

        // Overwrite source buffer while stream is done to verify OwnedLine ownership.
        for (auto &b : input) {
            b = std::byte{0x5A};
        }
    }
    CX_REQUIRE(detached_first);
    CX_CHECK(slice_equals(detached_first->text, "alpha"));
    std::cout<<"detached:"<<detached_first->text.utf8()<<";";

    const auto raw_cr_input = to_bytes("a\r\nb\n");
    cx::io::SpanReader raw_reader(cx::Bytes{raw_cr_input});
    cx::io::OwnedLineStreamOptions keep_cr{};
    keep_cr.line.buffer_bytes = 2;
    keep_cr.line.strip_cr_before_lf = false;
    cx::io::OwnedLineStream raw_stream(raw_reader, keep_cr);

    auto r1 = raw_stream.next();
    CX_REQUIRE(r1);
    CX_REQUIRE(*r1);
    CX_CHECK((*r1)->source_offset == 0);
    CX_CHECK((*r1)->line_number == 1);
    CX_CHECK((*r1)->terminated);
    CX_CHECK(slice_equals((*r1)->text, "a\r"));

    auto r2 = raw_stream.next();
    CX_REQUIRE(r2);
    CX_REQUIRE(*r2);
    CX_CHECK((*r2)->source_offset == 3);
    CX_CHECK((*r2)->line_number == 2);
    CX_CHECK((*r2)->terminated);
    CX_CHECK(slice_equals((*r2)->text, "b"));
    std::cout<<"raw:"<<(*r1)->text.utf8()<<","<<(*r2)->text.utf8()<<";";
}

CX_TEST("core_io", "owned_line_stream_incomplete_line_and_budget_error") {
    const auto input = to_bytes("one\ntwo");
    cx::io::SpanReader reader_drop(cx::Bytes{input});
    cx::io::OwnedLineStreamOptions drop_opts{};
    drop_opts.line.buffer_bytes = 4;
    drop_opts.allow_final_incomplete_line = false;
    cx::io::OwnedLineStream drop_stream(reader_drop, drop_opts);

    auto first = drop_stream.next();
    CX_REQUIRE(first);
    CX_REQUIRE(*first);
    CX_CHECK(slice_equals((*first)->text, "one"));

    auto second = drop_stream.next();
    CX_REQUIRE(second);
    CX_CHECK(!second->has_value());

    const auto budgeted_input = to_bytes("ab\ncd\nef");
    cx::io::SpanReader budget_reader(cx::Bytes{budgeted_input});
    cx::io::OwnedLineStreamOptions budget_opts{};
    budget_opts.line.buffer_bytes = 2;
    budget_opts.max_source_bytes = 4;
    cx::io::OwnedLineStream budget_stream(budget_reader, budget_opts);

    auto b1 = budget_stream.next();
    CX_REQUIRE(b1);
    CX_REQUIRE(*b1);
    CX_CHECK((*b1)->source_offset == 0);
    CX_CHECK((*b1)->line_number == 1);
    CX_CHECK(slice_equals((*b1)->text, "ab"));

    auto b2 = budget_stream.next();
    CX_REQUIRE(!b2);
    CX_CHECK(b2.error().reason == cx::io::OwnedLineStreamFailure::byte_budget_exceeded);
    CX_CHECK(b2.error().source_offset == 3);
    CX_CHECK(b2.error().line_number == 2);
    CX_CHECK(!b2.error().line_error.has_value());
    CX_CHECK(budget_reader.position() == 4);
    std::cout<<"drop:"<<(!second->has_value())<<";first:"<<(*first)->text.utf8()
             <<";budget:"<<b2.error().source_offset<<","<<b2.error().line_number<<","<<budget_reader.position()<<";";
}

CX_TEST("core_io", "owned_line_stream_validation_cancellation_and_reader_error") {
    // Empty scratch buffer.
    {
        const auto input = to_bytes("hi\n");
        cx::io::SpanReader reader(cx::Bytes{input});
        cx::io::OwnedLineStreamOptions opts{};
        opts.line.buffer_bytes = 0;
        cx::io::OwnedLineStream stream(reader, opts);
        auto res = stream.next();
        CX_REQUIRE(!res);
        CX_CHECK(res.error().reason == cx::io::OwnedLineStreamFailure::line_reader_error);
        CX_CHECK(res.error().line_error.has_value());
    }

    // Line exceeds max_line_bytes.
    {
        const auto input = to_bytes("abcd\n");
        cx::io::SpanReader reader(cx::Bytes{input});
        cx::io::OwnedLineStreamOptions opts{};
        opts.line.buffer_bytes = 8;
        opts.line.max_line_bytes = 3;
        cx::io::OwnedLineStream stream(reader, opts);
        auto res = stream.next();
        CX_REQUIRE(!res);
        CX_CHECK(res.error().reason == cx::io::OwnedLineStreamFailure::line_reader_error);
        CX_CHECK(res.error().source_offset == 0);
        CX_CHECK(res.error().line_number == 1);
        CX_CHECK(res.error().line_error.has_value());
    }

    // Invalid UTF-8 line payload.
    {
        const std::array<std::byte, 3> bad_utf8{
            std::byte{0x61}, std::byte{0xFF}, std::byte{0x0A},
        };
        cx::io::SpanReader reader(cx::Bytes{bad_utf8});
        cx::io::OwnedLineStreamOptions opts{};
        opts.line.buffer_bytes = 8;
        cx::io::OwnedLineStream stream(reader, opts);
        auto res = stream.next();
        CX_REQUIRE(!res);
        CX_CHECK(res.error().reason == cx::io::OwnedLineStreamFailure::line_reader_error);
        CX_CHECK(res.error().source_offset == 0);
        CX_CHECK(res.error().line_number == 1);
        CX_CHECK(res.error().line_error.has_value());
    }

    // Stop token cancellation between lines.
    {
        const auto input = to_bytes("first\nsecond\n");
        cx::io::SpanReader reader(cx::Bytes{input});
        std::stop_source stop_src;
        cx::io::OwnedLineStreamOptions opts{};
        opts.line.buffer_bytes = 4;
        cx::io::OwnedLineStream stream(reader, opts, stop_src.get_token());

        auto first = stream.next();
        CX_REQUIRE(first);
        CX_REQUIRE(*first);
        CX_CHECK(slice_equals((*first)->text, "first"));

        stop_src.request_stop();
        auto cancelled = stream.next();
        CX_REQUIRE(!cancelled);
        CX_CHECK(cancelled.error().reason == cx::io::OwnedLineStreamFailure::cancelled);
        CX_CHECK(cancelled.error().source_offset == 6);
        CX_CHECK(cancelled.error().line_number == 2);
        CX_CHECK(!cancelled.error().line_error.has_value());

        auto after_terminal = stream.next();
        CX_REQUIRE(!after_terminal);
        CX_CHECK(after_terminal.error().reason == cx::io::OwnedLineStreamFailure::line_reader_error);
        std::cout<<"cancel:"<<cancelled.error().source_offset<<","<<cancelled.error().line_number<<";";
    }

    // Underlying reader error transitions stream to terminal error state.
    {
        const auto input = to_bytes("ok\nfail\n");
        ChunkedFaultReader reader(cx::Bytes{input}, 3, 2);
        cx::io::OwnedLineStreamOptions opts{};
        opts.line.buffer_bytes = 4;
        cx::io::OwnedLineStream stream(reader, opts);

        auto first = stream.next();
        CX_REQUIRE(first);
        CX_REQUIRE(*first);
        CX_CHECK(slice_equals((*first)->text, "ok"));

        auto failed = stream.next();
        CX_REQUIRE(!failed);
        CX_CHECK(failed.error().reason == cx::io::OwnedLineStreamFailure::line_reader_error);
        CX_CHECK(failed.error().source_offset == 3);
        CX_CHECK(failed.error().line_number == 2);
        CX_CHECK(failed.error().line_error.has_value());

        auto sticky = stream.next();
        CX_REQUIRE(!sticky);
        CX_CHECK(sticky.error().reason == cx::io::OwnedLineStreamFailure::line_reader_error);
        std::cout<<"reader:"<<failed.error().source_offset<<","<<failed.error().line_number
                 <<";sticky:"<<(!sticky)<<";";
    }
}

CX_TEST("core_io", "transfer_session_eof_limit_exact_and_no_space") {
    // Full EOF transfer over small scratch budget.
    {
        const auto input = to_bytes("0123456789abcde");
        std::array<std::byte, 20> sink{};
        cx::io::SpanReader reader(cx::Bytes{input});
        cx::io::SpanWriter writer(cx::MutableBytes{sink});
        cx::io::TransferSession session(reader, writer, 4);

        auto status = session.pump();
        CX_REQUIRE(status);
        const auto [consumed, accepted, completion] = *status;
        CX_CHECK(consumed == 15);
        CX_CHECK(accepted == 15);
        CX_CHECK(completion == cx::io::TransferCompletion::eof);
        CX_CHECK(session.consumed() == 15);
        CX_CHECK(session.accepted() == 15);
        CX_CHECK(session.pending().empty());
        CX_CHECK(reader.position() == 15);
        CX_CHECK(writer.position() == 15);
        CX_CHECK(bytes_equal(cx::Bytes{sink}.first(15), "0123456789abcde"));

        auto repeat = session.pump();
        CX_REQUIRE(repeat);
        const auto [r_consumed, r_accepted, r_completion] = *repeat;
        CX_CHECK(r_consumed == 15);
        CX_CHECK(r_accepted == 15);
        CX_CHECK(r_completion == cx::io::TransferCompletion::eof);
        std::cout<<"eof:"<<consumed<<","<<accepted<<";repeat:"<<r_consumed<<","<<r_accepted<<";";
    }

    // Partial copy bounded by limit.
    {
        const auto input = to_bytes("0123456789abcde");
        std::array<std::byte, 16> sink{};
        cx::io::SpanReader reader(cx::Bytes{input});
        cx::io::SpanWriter writer(cx::MutableBytes{sink});
        cx::io::TransferOptions opts{};
        opts.limit = 7;
        cx::io::TransferSession session(reader, writer, 4, opts);

        auto status = session.pump();
        CX_REQUIRE(status);
        const auto [consumed, accepted, completion] = *status;
        CX_CHECK(consumed == 7);
        CX_CHECK(accepted == 7);
        CX_CHECK(completion == cx::io::TransferCompletion::limit);
        CX_CHECK(reader.position() == 7);
        CX_CHECK(writer.position() == 7);
        CX_CHECK(bytes_equal(cx::Bytes{sink}.first(7), "0123456"));
        std::cout<<"limit:"<<consumed<<","<<accepted<<";";
    }

    // Exact copy succeeding when source has enough bytes, failing on short EOF.
    {
        const auto input = to_bytes("0123456789abcde");
        std::array<std::byte, 16> sink{};
        cx::io::SpanReader reader(cx::Bytes{input});
        cx::io::SpanWriter writer(cx::MutableBytes{sink});
        cx::io::TransferOptions opts{};
        opts.exact = 7;
        cx::io::TransferSession session(reader, writer, 4, opts);

        auto status = session.pump();
        CX_REQUIRE(status);
        const auto [consumed, accepted, completion] = *status;
        CX_CHECK(consumed == 7);
        CX_CHECK(accepted == 7);
        CX_CHECK(completion == cx::io::TransferCompletion::exact);
        std::cout<<"exact:"<<consumed<<","<<accepted<<";";
    }
    {
        const auto input = to_bytes("0123456789abcde");
        std::array<std::byte, 32> sink{};
        cx::io::SpanReader reader(cx::Bytes{input});
        cx::io::SpanWriter writer(cx::MutableBytes{sink});
        cx::io::TransferOptions opts{};
        opts.exact = 20;
        cx::io::TransferSession session(reader, writer, 4, opts);

        auto status = session.pump();
        CX_REQUIRE(!status);
        CX_CHECK(status.error().reason == cx::io::CopyFailure::end_of_stream);
        CX_CHECK(status.error().consumed == 15);
        CX_CHECK(status.error().accepted == 15);
        CX_CHECK(status.error().pending == 0);
        CX_CHECK(status.error().progressKnown);
        std::cout<<"short:"<<status.error().consumed<<","<<status.error().accepted<<","<<status.error().pending<<";";
    }

    // Destination too small: retains unwritten pending bytes on writer_error.
    {
        const auto input = to_bytes("0123456789abcde");
        std::array<std::byte, 6> small_sink{};
        cx::io::SpanReader reader(cx::Bytes{input});
        cx::io::SpanWriter writer(cx::MutableBytes{small_sink});
        cx::io::TransferSession session(reader, writer, 4);

        auto status = session.pump();
        CX_REQUIRE(!status);
        CX_CHECK(status.error().reason == cx::io::CopyFailure::writer_error);
        CX_CHECK(status.error().consumed == 8);
        CX_CHECK(status.error().accepted == 6);
        CX_CHECK(status.error().pending == 2);
        CX_CHECK(status.error().progressKnown);
        CX_REQUIRE(status.error().writerCause.has_value());
        CX_CHECK(*status.error().writerCause == cx::io::MemoryStreamError::no_space);
        CX_CHECK(!status.error().readerCause.has_value());
        CX_CHECK(bytes_equal(cx::Bytes{small_sink}, "012345"));
        CX_CHECK(bytes_equal(session.pending(), "67"));
        std::cout<<"no-space:"<<status.error().consumed<<","<<status.error().accepted<<","<<status.error().pending<<";pending:";
        std::cout.write(reinterpret_cast<const char*>(session.pending().data()),session.pending().size());
        std::cout<<";";
    }
}

CX_TEST("core_io", "transfer_session_partial_io_fault_recovery_and_validation") {
    // Chunked partial reads/writes + recoverable writer_error and reader_error.
    {
        const auto input = to_bytes("0123456789ABCDEF");
        std::array<std::byte, 16> sink{};
        ChunkedFaultReader reader(cx::Bytes{input}, 3, 4);
        ChunkedFaultWriter writer(cx::MutableBytes{sink}, 2, 3);
        cx::io::TransferSession session(reader, writer, 6);

        auto first_stop = session.pump();
        CX_REQUIRE(!first_stop);
        CX_CHECK(first_stop.error().reason == cx::io::CopyFailure::writer_error);
        CX_CHECK(first_stop.error().consumed == 6);
        CX_CHECK(first_stop.error().accepted == 3);
        CX_CHECK(first_stop.error().pending == 3);
        CX_REQUIRE(first_stop.error().writerCause.has_value());
        CX_CHECK(*first_stop.error().writerCause == TestStreamFault::write_failed);
        CX_CHECK(bytes_equal(session.pending(), "345"));
        std::cout<<"write-stop:"<<first_stop.error().consumed<<","<<first_stop.error().accepted<<","<<first_stop.error().pending<<";pending:";
        std::cout.write(reinterpret_cast<const char*>(session.pending().data()),session.pending().size());
        std::cout<<";";

        auto second_stop = session.pump();
        CX_REQUIRE(!second_stop);
        CX_CHECK(second_stop.error().reason == cx::io::CopyFailure::reader_error);
        CX_CHECK(second_stop.error().consumed == 9);
        CX_CHECK(second_stop.error().accepted == 9);
        CX_CHECK(second_stop.error().pending == 0);
        CX_REQUIRE(second_stop.error().readerCause.has_value());
        CX_CHECK(*second_stop.error().readerCause == TestStreamFault::read_failed);
        CX_CHECK(session.pending().empty());
        std::cout<<"read-stop:"<<second_stop.error().consumed<<","<<second_stop.error().accepted<<","<<second_stop.error().pending<<";";

        auto finished = session.pump();
        CX_REQUIRE(finished);
        const auto [consumed, accepted, completion] = *finished;
        CX_CHECK(consumed == 16);
        CX_CHECK(accepted == 16);
        CX_CHECK(completion == cx::io::TransferCompletion::eof);
        CX_CHECK(bytes_equal(cx::Bytes{sink}, "0123456789ABCDEF"));
        std::cout<<"finished:"<<consumed<<","<<accepted<<";payload:";
        std::cout.write(reinterpret_cast<const char*>(sink.data()),sink.size());
        std::cout<<";";
    }

    // Invalid options, zero-ceiling shortcut, empty scratch, and no_progress.
    {
        const auto input = to_bytes("abc");
        std::array<std::byte, 4> sink{};
        cx::io::SpanReader reader(cx::Bytes{input});
        cx::io::SpanWriter writer(cx::MutableBytes{sink});
        cx::io::TransferOptions both{};
        both.limit = 2;
        both.exact = 2;
        cx::io::TransferSession session(reader, writer, 4, both);

        auto res = session.pump();
        CX_REQUIRE(!res);
        CX_CHECK(res.error().reason == cx::io::CopyFailure::invalid_options);
    }
    {
        const auto input = to_bytes("abc");
        std::array<std::byte, 4> sink{};
        cx::io::SpanReader reader(cx::Bytes{input});
        cx::io::SpanWriter writer(cx::MutableBytes{sink});
        cx::io::TransferOptions zero_limit{};
        zero_limit.limit = 0;
        cx::io::TransferSession session(reader, writer, 0, zero_limit);

        auto res = session.pump();
        CX_REQUIRE(res);
        const auto [consumed, accepted, completion] = *res;
        CX_CHECK(consumed == 0);
        CX_CHECK(accepted == 0);
        CX_CHECK(completion == cx::io::TransferCompletion::limit);
    }
    {
        const auto input = to_bytes("abc");
        std::array<std::byte, 4> sink{};
        cx::io::SpanReader reader(cx::Bytes{input});
        cx::io::SpanWriter writer(cx::MutableBytes{sink});
        cx::io::TransferSession session(reader, writer, 0);

        auto res = session.pump();
        CX_REQUIRE(!res);
        CX_CHECK(res.error().reason == cx::io::CopyFailure::empty_scratch);
    }
    {
        const auto input = to_bytes("abc");
        std::array<std::byte, 4> sink{};
        ChunkedFaultReader stalled_reader(cx::Bytes{input}, 2, std::nullopt, true);
        cx::io::SpanWriter writer(cx::MutableBytes{sink});
        cx::io::TransferSession session(stalled_reader, writer, 4);

        auto res = session.pump();
        CX_REQUIRE(!res);
        CX_CHECK(res.error().reason == cx::io::CopyFailure::no_progress);
    }
    {
        const auto input = to_bytes("abc");
        std::array<std::byte, 4> sink{};
        cx::io::SpanReader reader(cx::Bytes{input});
        ChunkedFaultWriter stalled_writer(cx::MutableBytes{sink}, 2, std::nullopt, true);
        cx::io::TransferSession session(reader, stalled_writer, 4);

        auto res = session.pump();
        CX_REQUIRE(!res);
        CX_CHECK(res.error().reason == cx::io::CopyFailure::no_progress);
    }
}

} // namespace

int main(int argc, char **argv) {
    return cx::test::run_main(cx::test::registry(), argc, argv, std::cout, std::cerr);
}
