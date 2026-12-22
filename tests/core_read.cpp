// SPDX-License-Identifier: Apache-2.0
#include <cx/core.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace {

enum class FakeError : std::uint8_t {
    would_block,
    disconnected,
};

struct ScriptStep {
    enum class Kind : std::uint8_t {
        data,
        eof_empty,
        no_progress,
        error,
        forged_count,
    };
    Kind kind;
    std::size_t count;
    bool eof;
    FakeError err;
};

// Deterministic scripted Reader using cx::io::Read protocol.
// Safe for forged-count tests: never writes past the caller-supplied span.
class ScriptedReader {
    std::vector<std::byte> payload_;
    std::vector<ScriptStep> steps_;
    std::size_t payload_pos_ = 0;
    std::size_t step_pos_ = 0;

  public:
    std::size_t calls = 0;
    std::vector<std::size_t> request_sizes;

    ScriptedReader(const std::vector<std::byte> &payload, const std::vector<ScriptStep> &steps)
        : payload_(payload), steps_(steps) {}

    [[nodiscard]] cx::Result<cx::io::Read, FakeError>
    read_some(cx::MutableBytes dst) noexcept {
        ++calls;
        request_sizes.push_back(dst.size());
        if (step_pos_ >= steps_.size())
            return cx::io::Read{0, true};
        const ScriptStep st = steps_[step_pos_];
        ++step_pos_;
        switch (st.kind) {
        case ScriptStep::Kind::data: {
            const std::size_t avail = payload_.size() - payload_pos_;
            std::size_t n = st.count;
            if (n > dst.size())
                n = dst.size();
            if (n > avail)
                n = avail;
            for (std::size_t i = 0; i < n; ++i)
                dst[i] = payload_[payload_pos_ + i];
            payload_pos_ += n;
            return cx::io::Read{n, st.eof};
        }
        case ScriptStep::Kind::eof_empty:
            return cx::io::Read{0, true};
        case ScriptStep::Kind::no_progress:
            return cx::io::Read{0, false};
        case ScriptStep::Kind::error:
            return std::unexpected(st.err);
        case ScriptStep::Kind::forged_count:
            // Intentionally returns a count larger than dst.size() without
            // writing past dst.
            return cx::io::Read{dst.size() + st.count, st.eof};
        }
        return cx::io::Read{0, true};
    }

    [[nodiscard]] std::size_t payload_consumed() const noexcept { return payload_pos_; }
};

std::vector<std::byte> bytes_from_sv(std::string_view sv) {
    std::vector<std::byte> out;
    out.reserve(sv.size());
    for (std::size_t i = 0; i < sv.size(); ++i)
        out.push_back(static_cast<std::byte>(static_cast<unsigned char>(sv[i])));
    return out;
}

bool bytes_equal(cx::Bytes a, cx::Bytes b) noexcept {
    if (a.size() != b.size())
        return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (a[i] != b[i])
            return false;
    }
    return true;
}

void check(int &failures, bool cond, std::string_view msg) {
    if (!cond) {
        std::cerr << "FAIL: " << msg << '\n';
        ++failures;
    }
}

} // namespace

int main() {
    static_assert(cx::io::ReadOptions{}.max_bytes == std::size_t{16} * 1024u * 1024u);
    static_assert(sizeof(cx::Error) == 2);
    static_assert(cx::io::error_code(cx::io::ReadFailure::empty_scratch) ==
                  "cx.io.empty_scratch");
    static_assert(cx::io::error_code(cx::io::ReadFailure::limit_exceeded) ==
                  "cx.io.limit_exceeded");
    static_assert(cx::io::error_code(cx::io::ReadFailure::no_progress) ==
                  "cx.io.no_progress");
    static_assert(cx::io::error_code(cx::io::ReadFailure::reader_error) ==
                  "cx.io.reader_error");
    static_assert(cx::io::error_code(cx::io::ReadFailure::invalid_count) ==
                  "cx.io.invalid_count");
    static_assert(cx::io::error_code(cx::io::ReadFailure::invalid_utf8) ==
                  "cx.text.invalid_utf8");

    int failures = 0;
    auto expect = [&](bool cond, std::string_view msg) { check(failures, cond, msg); };

    // 1. Empty scratch rejected immediately (0 reader calls), including max_bytes == 0.
    {
        ScriptedReader r1(bytes_from_sv("abc"),
                          {{ScriptStep::Kind::data, 3, true, FakeError::would_block}});
        auto res1 = cx::io::read_bytes(r1, cx::MutableBytes{}, {.max_bytes = 16});
        expect(!res1.has_value(), "empty scratch rejected for max_bytes=16");
        if (!res1) {
            expect(res1.error().reason == cx::io::ReadFailure::empty_scratch,
                   "empty scratch reason");
            expect(res1.error().code() == "cx.io.empty_scratch", "empty scratch code");
            expect(res1.error().consumed == 0 && res1.error().progressKnown,
                   "empty scratch consumed=0 progressKnown=true");
            expect(!res1.error().cause.has_value() && !res1.error().utf8Offset.has_value(),
                   "empty scratch no cause or utf8Offset");
        }
        expect(r1.calls == 0, "empty scratch makes zero reader calls (max_bytes=16)");

        ScriptedReader r2({}, {});
        auto res2 = cx::io::read_bytes(r2, cx::MutableBytes{}, {.max_bytes = 0});
        expect(!res2.has_value(), "empty scratch rejected even when max_bytes=0");
        if (!res2) {
            expect(res2.error().reason == cx::io::ReadFailure::empty_scratch,
                   "empty scratch reason for max_bytes=0");
        }
        expect(r2.calls == 0, "empty scratch makes zero reader calls (max_bytes=0)");

        ScriptedReader r3({}, {});
        auto res3 = cx::io::read_text(r3, cx::MutableBytes{}, {.max_bytes = 0});
        expect(!res3.has_value(), "read_text rejects empty scratch when max_bytes=0");
        expect(r3.calls == 0, "read_text empty scratch makes zero reader calls");
    }

    // 2. SpanReader reuse: tiny scratch, binary bytes with embedded NUL, zero-length source.
    {
        const std::vector<std::byte> raw = {
            std::byte{0x00}, std::byte{0x01}, std::byte{0x7F},
            std::byte{0x80}, std::byte{0x00}, std::byte{0xFF},
        };
        std::array<std::byte, 2> tiny_scratch{};
        cx::io::SpanReader sr(raw);
        auto res = cx::io::read_bytes(sr, tiny_scratch);
        expect(res.has_value(), "SpanReader read_bytes with 2-byte scratch succeeds");
        if (res) {
            const cx::Buffer &buf = *res;
            expect(bytes_equal(buf.bytes(), raw), "binary bytes including NUL/0xFF preserved");
        }
        expect(sr.position() == raw.size() && sr.remaining() == 0,
               "SpanReader consumed completely");

        // Zero-length source with default limit and with max_bytes == 0.
        std::array<std::byte, 1> one_scratch{};
        cx::io::SpanReader empty_sr1(cx::Bytes{});
        auto empty_res1 = cx::io::read_bytes(empty_sr1, one_scratch);
        expect(empty_res1.has_value(), "empty SpanReader succeeds with default limit");
        if (empty_res1) {
            expect(empty_res1->empty(), "empty SpanReader yields empty Buffer");
        }

        cx::io::SpanReader empty_sr2(cx::Bytes{});
        auto empty_res2 = cx::io::read_bytes(empty_sr2, one_scratch, {.max_bytes = 0});
        expect(empty_res2.has_value(), "empty SpanReader succeeds with max_bytes=0");
        if (empty_res2) {
            expect(empty_res2->empty(), "empty SpanReader yields empty Buffer at max_bytes=0");
        }

        cx::io::SpanReader empty_sr3(cx::Bytes{});
        auto empty_txt = cx::io::read_text(empty_sr3, one_scratch, {.max_bytes = 0});
        expect(empty_txt.has_value(), "empty SpanReader read_text succeeds at max_bytes=0");
        if (empty_txt) {
            expect(empty_txt->empty(), "empty SpanReader yields empty Text");
        }
    }

    // 3. Inclusive limit and 1-byte overflow probe (including max_bytes == 0).
    {
        const auto payload = bytes_from_sv("0123456789");
        std::array<std::byte, 8> scratch{};

        // Exact limit with EOF attached (SpanReader sets eof on final byte).
        cx::io::SpanReader exact_sr(cx::Bytes(payload).first(5));
        auto exact_res = cx::io::read_bytes(exact_sr, scratch, {.max_bytes = 5});
        expect(exact_res.has_value(), "exact max_bytes SpanReader succeeds");
        if (exact_res) {
            const cx::Buffer &buf = *exact_res;
            expect(bytes_equal(buf.bytes(), cx::Bytes(payload).first(5)),
                   "exact max_bytes content matches");
        }
        expect(exact_sr.position() == 5, "exact max_bytes consumed 5");

        // Stream exceeding limit (10 bytes, max_bytes=5): consumes at most max_bytes + 1 = 6.
        cx::io::SpanReader over_sr(payload);
        auto over_res = cx::io::read_bytes(over_sr, scratch, {.max_bytes = 5});
        expect(!over_res.has_value(), "over-limit SpanReader fails");
        if (!over_res) {
            expect(over_res.error().reason == cx::io::ReadFailure::limit_exceeded,
                   "over-limit reason is limit_exceeded");
            expect(over_res.error().code() == "cx.io.limit_exceeded", "over-limit code");
            expect(over_res.error().consumed == 6, "over-limit consumed == max_bytes + 1");
            expect(over_res.error().progressKnown, "over-limit progressKnown == true");
            expect(!over_res.error().cause.has_value() && !over_res.error().utf8Offset.has_value(),
                   "over-limit has no cause/utf8Offset");
        }
        expect(over_sr.position() == 6, "SpanReader advanced by at most max_bytes + 1 bytes");

        // max_bytes == 0 with non-empty stream consumes exactly 1 probe byte.
        cx::io::SpanReader zero_over_sr(payload);
        auto zero_over = cx::io::read_bytes(zero_over_sr, scratch, {.max_bytes = 0});
        expect(!zero_over.has_value(), "max_bytes=0 rejects non-empty stream");
        if (!zero_over) {
            expect(zero_over.error().reason == cx::io::ReadFailure::limit_exceeded,
                   "max_bytes=0 overflow reason");
            expect(zero_over.error().consumed == 1 && zero_over.error().progressKnown,
                   "max_bytes=0 overflow consumed == 1");
        }
        expect(zero_over_sr.position() == 1, "max_bytes=0 consumed exactly 1 probe byte");

        // Scripted exact limit without EOF on last data chunk -> 1-byte probe sees EOF.
        ScriptedReader sep_eof(
            bytes_from_sv("abcde"),
            {
                {ScriptStep::Kind::data, 3, false, FakeError::would_block},
                {ScriptStep::Kind::data, 2, false, FakeError::would_block},
                {ScriptStep::Kind::eof_empty, 0, true, FakeError::would_block},
            });
        auto sep_res = cx::io::read_bytes(sep_eof, scratch, {.max_bytes = 5});
        expect(sep_res.has_value(), "exact max_bytes with separate EOF probe succeeds");
        if (sep_res) {
            const cx::Buffer &buf = *sep_res;
            expect(bytes_equal(buf.bytes(), bytes_from_sv("abcde")),
                   "separate EOF probe preserves all 5 bytes");
        }
        expect(sep_eof.calls == 3 && sep_eof.request_sizes.size() == 3 &&
                   sep_eof.request_sizes[0] == 5 && sep_eof.request_sizes[1] == 2 &&
                   sep_eof.request_sizes[2] == 1,
               "requests never exceed remaining and probe requests exactly 1 byte");

        // Scripted 1-byte-over with separate probe.
        ScriptedReader sep_over(
            bytes_from_sv("abcdefghi"),
            {
                {ScriptStep::Kind::data, 5, false, FakeError::would_block},
                {ScriptStep::Kind::data, 1, false, FakeError::would_block},
            });
        auto sep_over_res = cx::io::read_bytes(sep_over, scratch, {.max_bytes = 5});
        expect(!sep_over_res.has_value(), "separate probe detects 1 byte over limit");
        if (!sep_over_res) {
            expect(sep_over_res.error().reason == cx::io::ReadFailure::limit_exceeded &&
                       sep_over_res.error().consumed == 6 && sep_over_res.error().progressKnown,
                   "separate probe reports consumed=6 limit_exceeded");
        }
        expect(sep_over.calls == 2 && sep_over.request_sizes.size() == 2 &&
                   sep_over.request_sizes[1] == 1 && sep_over.payload_consumed() == 6,
               "separate overflow probe requested 1 byte and stopped");
    }

    // 4. Zero-progress and would_block / endpoint error propagation (no retry/busy-loop).
    {
        std::array<std::byte, 4> scratch{};

        // Mid-stream no_progress.
        ScriptedReader np_mid(
            bytes_from_sv("abcd"),
            {
                {ScriptStep::Kind::data, 2, false, FakeError::would_block},
                {ScriptStep::Kind::no_progress, 0, false, FakeError::would_block},
                {ScriptStep::Kind::data, 2, true, FakeError::would_block},
            });
        auto np_mid_res = cx::io::read_bytes(np_mid, scratch, {.max_bytes = 10});
        expect(!np_mid_res.has_value(), "mid-stream Read{0,false} fails no_progress");
        if (!np_mid_res) {
            expect(np_mid_res.error().reason == cx::io::ReadFailure::no_progress &&
                       np_mid_res.error().consumed == 2 && np_mid_res.error().progressKnown &&
                       !np_mid_res.error().cause.has_value(),
                   "mid-stream no_progress preserves consumed=2");
        }
        expect(np_mid.calls == 2, "mid-stream no_progress does not busy-loop");

        // Probe-stage no_progress at exact max_bytes.
        ScriptedReader np_probe(
            bytes_from_sv("abc"),
            {
                {ScriptStep::Kind::data, 3, false, FakeError::would_block},
                {ScriptStep::Kind::no_progress, 0, false, FakeError::would_block},
            });
        auto np_probe_res = cx::io::read_bytes(np_probe, scratch, {.max_bytes = 3});
        expect(!np_probe_res.has_value(), "probe Read{0,false} fails no_progress");
        if (!np_probe_res) {
            expect(np_probe_res.error().reason == cx::io::ReadFailure::no_progress &&
                       np_probe_res.error().consumed == 3 && np_probe_res.error().progressKnown,
                   "probe no_progress preserves consumed=3");
        }
        expect(np_probe.calls == 2, "probe no_progress does not retry");

        // would_block mid-stream: propagated immediately without retry.
        ScriptedReader wb_mid(
            bytes_from_sv("abcdef"),
            {
                {ScriptStep::Kind::data, 3, false, FakeError::would_block},
                {ScriptStep::Kind::error, 0, false, FakeError::would_block},
                {ScriptStep::Kind::data, 3, true, FakeError::would_block},
            });
        auto wb_res = cx::io::read_bytes(wb_mid, scratch, {.max_bytes = 10});
        expect(!wb_res.has_value(), "would_block error propagates");
        if (!wb_res) {
            expect(wb_res.error().reason == cx::io::ReadFailure::reader_error,
                   "would_block reason is reader_error");
            expect(wb_res.error().code() == "cx.io.reader_error", "reader_error code");
            expect(wb_res.error().consumed == 3 && wb_res.error().progressKnown,
                   "would_block preserves confirmed prior consumed=3");
            expect(wb_res.error().cause.has_value(), "would_block preserves cause");
            if (wb_res.error().cause) {
                expect(*wb_res.error().cause == FakeError::would_block,
                       "cause equals FakeError::would_block");
            }
        }
        expect(wb_mid.calls == 2, "would_block is never retried");

        // Error during 1-byte probe.
        ScriptedReader err_probe(
            bytes_from_sv("abc"),
            {
                {ScriptStep::Kind::data, 3, false, FakeError::would_block},
                {ScriptStep::Kind::error, 0, false, FakeError::disconnected},
            });
        auto ep_res = cx::io::read_bytes(err_probe, scratch, {.max_bytes = 3});
        expect(!ep_res.has_value(), "probe error propagates");
        if (!ep_res) {
            expect(ep_res.error().reason == cx::io::ReadFailure::reader_error &&
                       ep_res.error().consumed == 3 && ep_res.error().progressKnown &&
                       ep_res.error().cause.has_value(),
                   "probe error preserves consumed=3 and cause");
            if (ep_res.error().cause) {
                expect(*ep_res.error().cause == FakeError::disconnected,
                       "probe error cause equals disconnected");
            }
        }
        expect(err_probe.calls == 2, "probe error is never retried");
    }

    // 5. Safe forged oversized count rejected before copying, progressKnown=false.
    {
        std::array<std::byte, 4> scratch{};

        ScriptedReader forged_main(
            bytes_from_sv("ab"),
            {
                {ScriptStep::Kind::data, 2, false, FakeError::would_block},
                {ScriptStep::Kind::forged_count, 1, false, FakeError::would_block},
            });
        auto fm_res = cx::io::read_bytes(forged_main, scratch, {.max_bytes = 10});
        expect(!fm_res.has_value(), "forged count in main loop fails");
        if (!fm_res) {
            expect(fm_res.error().reason == cx::io::ReadFailure::invalid_count,
                   "forged count reason is invalid_count");
            expect(fm_res.error().code() == "cx.io.invalid_count", "invalid_count code");
            expect(fm_res.error().consumed == 2,
                   "forged count preserves confirmed lower bound consumed=2");
            expect(!fm_res.error().progressKnown, "forged count sets progressKnown=false");
            expect(!fm_res.error().cause.has_value() && !fm_res.error().utf8Offset.has_value(),
                   "forged count has no cause or utf8Offset");
        }
        expect(forged_main.calls == 2, "forged count stops immediately");

        ScriptedReader forged_probe(
            bytes_from_sv("abc"),
            {
                {ScriptStep::Kind::data, 3, false, FakeError::would_block},
                {ScriptStep::Kind::forged_count, 1, true, FakeError::would_block},
            });
        auto fp_res = cx::io::read_bytes(forged_probe, scratch, {.max_bytes = 3});
        expect(!fp_res.has_value(), "forged count on 1-byte probe fails");
        if (!fp_res) {
            expect(fp_res.error().reason == cx::io::ReadFailure::invalid_count &&
                       fp_res.error().consumed == 3 && !fp_res.error().progressKnown,
                   "probe forged count preserves lower bound consumed=3 and progressKnown=false");
        }
        expect(forged_probe.calls == 2, "probe forged count stops immediately");
    }

    // 6. read_text: split multi-width UTF-8, embedded NUL, invalid/truncated UTF-8 offsets.
    {
        // "A" (1B) + "é" (2B: C3 A9) + "小" (3B: E5 B0 8F) + NUL (1B: 00) + "🚀" (4B: F0 9F 9A 80)
        // Total = 11 bytes, 5 Unicode scalars.
        std::string utf8_raw;
        utf8_raw.push_back('A');
        utf8_raw.append("\xC3\xA9");
        utf8_raw.append("\xE5\xB0\x8F");
        utf8_raw.push_back('\0');
        utf8_raw.append("\xF0\x9F\x9A\x80");
        const auto utf8_bytes = bytes_from_sv(utf8_raw);

        // Read with 1-byte scratch and 2-byte scratch (splits every multi-byte sequence).
        std::array<std::byte, 1> s1{};
        cx::io::SpanReader sr1(utf8_bytes);
        auto txt1 = cx::io::read_text(sr1, s1);
        expect(txt1.has_value(), "read_text succeeds with 1-byte scratch splitting UTF-8");
        if (txt1) {
            expect(txt1->byte_size() == 11, "split UTF-8 byte_size == 11");
            expect(txt1->code_points() == 5, "split UTF-8 code_points == 5");
            expect(txt1->utf8() == std::string_view(utf8_raw),
                   "split UTF-8 exact bytes including embedded NUL preserved");
            expect(txt1->utf8()[6] == '\0', "embedded NUL preserved at byte 6");
        }

        std::array<std::byte, 2> s2{};
        cx::io::SpanReader sr2(utf8_bytes);
        auto txt2 = cx::io::read_text(sr2, s2, {.max_bytes = 11});
        expect(txt2.has_value(), "read_text succeeds with 2-byte scratch at exact max_bytes=11");
        if (txt2) {
            expect(txt2->utf8() == std::string_view(utf8_raw), "2-byte scratch exact bytes match");
        }

        // Invalid UTF-8 spanning chunk boundary:
        // bytes 0..1 = "ok", 2..4 = "小" (E5 B0 8F), 5..7 = invalid 3-byte (E2 82 28), 8..13 = "SECRET"
        // With 2-byte scratch, E2 is in chunk 2 (bytes 4..5) and 82 is in chunk 3 (bytes 6..7).
        std::string bad_utf8;
        bad_utf8.append("ok");
        bad_utf8.append("\xE5\xB0\x8F");
        bad_utf8.push_back(static_cast<char>(0xE2));
        bad_utf8.push_back(static_cast<char>(0x82));
        bad_utf8.push_back(static_cast<char>(0x28));
        bad_utf8.append("SECRET");
        const auto bad_bytes = bytes_from_sv(bad_utf8);

        cx::io::SpanReader bad_sr(bad_bytes);
        auto bad_txt = cx::io::read_text(bad_sr, s2);
        expect(!bad_txt.has_value(), "invalid UTF-8 spanning chunks fails");
        if (!bad_txt) {
            expect(bad_txt.error().reason == cx::io::ReadFailure::invalid_utf8,
                   "invalid UTF-8 reason");
            expect(bad_txt.error().code() == "cx.text.invalid_utf8",
                   "invalid UTF-8 stable code");
            expect(bad_txt.error().consumed == bad_bytes.size() && bad_txt.error().progressKnown,
                   "invalid UTF-8 reports complete stream consumed count");
            expect(!bad_txt.error().cause.has_value(), "invalid UTF-8 has no endpoint cause");
            expect(bad_txt.error().utf8Offset.has_value(), "invalid UTF-8 sets utf8Offset");
            if (bad_txt.error().utf8Offset) {
                expect(*bad_txt.error().utf8Offset == 5,
                       "invalid UTF-8 exact stream byte offset == 5");
            }
            expect(bad_txt.error().code().find("SECRET") == std::string_view::npos,
                   "error code never echoes input bytes");
        }

        // Truncated 4-byte UTF-8 sequence at EOF: "ab" + F0 9F 9A (missing final byte).
        std::string trunc_utf8;
        trunc_utf8.append("ab");
        trunc_utf8.push_back(static_cast<char>(0xF0));
        trunc_utf8.push_back(static_cast<char>(0x9F));
        trunc_utf8.push_back(static_cast<char>(0x9A));
        const auto trunc_bytes = bytes_from_sv(trunc_utf8);

        cx::io::SpanReader trunc_sr(trunc_bytes);
        auto trunc_txt = cx::io::read_text(trunc_sr, s2);
        expect(!trunc_txt.has_value(), "truncated UTF-8 at EOF fails");
        if (!trunc_txt) {
            expect(trunc_txt.error().reason == cx::io::ReadFailure::invalid_utf8 &&
                       trunc_txt.error().consumed == 5 && trunc_txt.error().progressKnown &&
                       trunc_txt.error().utf8Offset.has_value(),
                   "truncated UTF-8 error metadata accurate");
            if (trunc_txt.error().utf8Offset) {
                expect(*trunc_txt.error().utf8Offset == 2,
                       "truncated UTF-8 exact stream byte offset == 2");
            }
        }

        // read_text limit_exceeded triggers before UTF-8 validation when stream exceeds max_bytes.
        cx::io::SpanReader over_bad_sr(bad_bytes);
        auto over_bad = cx::io::read_text(over_bad_sr, s2, {.max_bytes = 4});
        expect(!over_bad.has_value(), "read_text over limit fails");
        if (!over_bad) {
            expect(over_bad.error().reason == cx::io::ReadFailure::limit_exceeded &&
                       over_bad.error().consumed == 5 && over_bad.error().progressKnown &&
                       !over_bad.error().utf8Offset.has_value(),
                   "read_text limit_exceeded stops at max_bytes+1 without UTF-8 error");
        }
        expect(over_bad_sr.position() == 5, "read_text stopped at max_bytes + 1 = 5");
    }

    if (failures != 0) {
        std::cerr << "TOTAL FAILURES: " << failures << '\n';
        return 1;
    }
    std::cout << "CORE_READ_OK\n";
    return 0;
}
