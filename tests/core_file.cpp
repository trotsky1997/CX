// SPDX-License-Identifier: Apache-2.0
#include <cx/core.hpp>
#include <cx/fs/file.hpp>

#include <array>
#include <cstddef>
#include <filesystem>
#include <iostream>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

void check(int &failures, bool cond, std::string_view msg) {
    if (!cond) {
        std::cerr << "FAIL: " << msg << '\n';
        ++failures;
    }
}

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

void remove_if_present(const cx::Path &p) {
    std::error_code ec;
    std::filesystem::remove(p.native(), ec);
}

} // namespace

int main() {
    static_assert(sizeof(cx::Error) == 2);
    static_assert(!std::is_copy_constructible_v<cx::fs::File>);
    static_assert(!std::is_copy_assignable_v<cx::fs::File>);
    static_assert(std::is_move_constructible_v<cx::fs::File>);
    static_assert(std::is_move_assignable_v<cx::fs::File>);
    static_assert(cx::fs::FileError(cx::fs::FileErrorCode::open_failed,
                                    cx::fs::FileOperation::open_read)
                      .code() == "cx.fs.open_failed");
    static_assert(cx::fs::FileError(cx::fs::FileErrorCode::invalid_write_mode,
                                    cx::fs::FileOperation::open_write)
                      .code() == "cx.fs.invalid_write_mode");
    static_assert(cx::fs::FileError(cx::fs::FileErrorCode::closed).code() == "cx.fs.closed");
    static_assert(cx::fs::FileError(cx::fs::FileErrorCode::wrong_mode).code() ==
                  "cx.fs.wrong_mode");

    int failures = 0;
    auto expect = [&](bool cond, std::string_view msg) { check(failures, cond, msg); };

    // Prepare workspace temp directory under build/file-stream-review/tmp.
    auto dir_res = cx::Path::from_utf8("build/file-stream-review/tmp");
    expect(dir_res.has_value(), "temp directory Path::from_utf8 succeeds");
    if (!dir_res)
        return 1;
    std::error_code mk_ec;
    std::filesystem::create_directories(dir_res->native(), mk_ec);
    expect(!mk_ec, "create_directories for build/file-stream-review/tmp succeeds");

    auto src_name = cx::Path::from_utf8("测试_café_🚀.bin");
    auto dst_name = cx::Path::from_utf8("copy_小满.bin");
    auto missing_name = cx::Path::from_utf8("missing_SECRET_不存在.bin");
    auto invalid_mode_name = cx::Path::from_utf8("never_created_无效模式.bin");
    expect(src_name.has_value() && dst_name.has_value() && missing_name.has_value() &&
               invalid_mode_name.has_value(),
           "Unicode temp filenames construct cleanly");
    if (!src_name || !dst_name || !missing_name || !invalid_mode_name)
        return 1;

    auto src_path_res = dir_res->join(*src_name);
    auto dst_path_res = dir_res->join(*dst_name);
    auto missing_path_res = dir_res->join(*missing_name);
    auto invalid_mode_path_res = dir_res->join(*invalid_mode_name);
    expect(src_path_res.has_value() && dst_path_res.has_value() && missing_path_res.has_value() &&
               invalid_mode_path_res.has_value(),
           "join Unicode temp file paths succeeds");
    if (!src_path_res || !dst_path_res || !missing_path_res || !invalid_mode_path_res)
        return 1;

    const cx::Path &src_path = *src_path_res;
    const cx::Path &dst_path = *dst_path_res;
    const cx::Path &missing_path = *missing_path_res;
    const cx::Path &invalid_mode_path = *invalid_mode_path_res;

    // Ensure clean starting state for these individual task-owned files.
    remove_if_present(src_path);
    remove_if_present(dst_path);
    remove_if_present(missing_path);
    remove_if_present(invalid_mode_path);

    // Binary + embedded NUL + multi-byte UTF-8 payload.
    std::string payload_str;
    payload_str.push_back('A');
    payload_str.push_back('\0');
    payload_str.append("\xC3\xA9");         // é (2B)
    payload_str.append("\xE5\xB0\x8F");     // 小 (3B)
    payload_str.append("\xF0\x9F\x9A\x80"); // 🚀 (4B)
    payload_str.push_back('\0');
    payload_str.append("tail");
    const std::vector<std::byte> payload = bytes_from_sv(payload_str);

    // 1. Missing source and empty path fail with open_failed (distinct from empty file,
    //    never triggering UCRT invalid parameter handler, never echoing paths).
    {
        auto missing = cx::fs::open_read(missing_path);
        expect(!missing.has_value(), "open_read on missing file fails");
        if (!missing) {
            expect(missing.error().kind() == cx::fs::FileErrorCode::open_failed,
                   "missing file reports open_failed");
            expect(missing.error().operation_id() == cx::fs::FileOperation::open_read,
                   "missing file reports open_read operation");
            expect(missing.error().message().find("SECRET") == std::string_view::npos &&
                       missing.error().code().find("SECRET") == std::string_view::npos,
                   "error never echoes path");
        }
        auto empty_r = cx::fs::open_read(cx::Path{});
        expect(!empty_r.has_value(), "open_read on empty Path fails cleanly");
        if (!empty_r) {
            expect(empty_r.error().kind() == cx::fs::FileErrorCode::open_failed,
                   "empty Path read reports open_failed");
        }
        auto empty_w = cx::fs::open_write(cx::Path{}, cx::fs::WriteMode::create_new);
        expect(!empty_w.has_value(), "open_write on empty Path fails cleanly");
        if (!empty_w) {
            expect(empty_w.error().kind() == cx::fs::FileErrorCode::open_failed,
                   "empty Path write reports open_failed");
        }
    }

    // 2. create_new succeeds on new Unicode path, writes via io::transfer, preserves existing
    //    content when a second create_new fails.
    {
        auto writer_res = cx::fs::open_write(src_path, cx::fs::WriteMode::create_new);
        expect(writer_res.has_value(), "open_write create_new succeeds on fresh Unicode path");
        if (writer_res) {
            expect(writer_res->is_open(), "opened write File reports is_open() == true");

            // Zero-length write succeeds with 0 without flushing/I/O.
            auto zw = writer_res->write_some(cx::Bytes{});
            expect(zw.has_value(), "zero-length write_some succeeds");
            if (zw) {
                expect(*zw == 0, "zero-length write_some returns 0");
            }

            // Wrong-mode read on write-only File fails with wrong_mode (even for empty span).
            std::array<std::byte, 4> rbuf{};
            auto bad_r1 = writer_res->read_some(rbuf);
            expect(!bad_r1.has_value(), "read_some on write File fails");
            if (!bad_r1) {
                expect(bad_r1.error().kind() == cx::fs::FileErrorCode::wrong_mode,
                       "read_some on write File reports wrong_mode");
            }
            auto bad_r2 = writer_res->read_some(cx::MutableBytes{});
            expect(!bad_r2.has_value(), "empty read_some on write File still reports wrong_mode");
            if (!bad_r2) {
                expect(bad_r2.error().kind() == cx::fs::FileErrorCode::wrong_mode,
                       "empty read_some on write File reports wrong_mode");
            }

            cx::io::SpanReader sr(payload);
            std::array<std::byte, 3> tiny_scratch{};
            auto xfer = cx::io::transfer(sr, *writer_res, tiny_scratch);
            expect(xfer.has_value(), "io::transfer SpanReader -> File succeeds");
            if (xfer) {
                expect(xfer->consumed == payload.size() && xfer->accepted == payload.size() &&
                           xfer->completion == cx::io::TransferCompletion::eof,
                       "io::transfer wrote all bytes to File");
            }

            auto fl = writer_res->flush();
            expect(fl.has_value(), "flush() succeeds on write File");
            auto cl = writer_res->close();
            expect(cl.has_value(), "close() succeeds on write File");
            expect(!writer_res->is_open(), "closed File reports is_open() == false");

            // Double close and post-close operations return closed with no I/O.
            auto cl2 = writer_res->close();
            expect(!cl2.has_value(), "double close fails");
            if (!cl2) {
                expect(cl2.error().kind() == cx::fs::FileErrorCode::closed,
                       "double close reports closed");
            }
            auto post_w = writer_res->write_some(payload);
            expect(!post_w.has_value(), "write_some after close fails");
            if (!post_w) {
                expect(post_w.error().kind() == cx::fs::FileErrorCode::closed,
                       "write_some after close reports closed");
            }
            auto post_fl = writer_res->flush();
            expect(!post_fl.has_value(), "flush after close fails");
            if (!post_fl) {
                expect(post_fl.error().kind() == cx::fs::FileErrorCode::closed,
                       "flush after close reports closed");
            }
        }

        // Second create_new on existing target MUST fail and preserve existing bytes.
        auto dup = cx::fs::open_write(src_path, cx::fs::WriteMode::create_new);
        expect(!dup.has_value(), "create_new fails on existing target");
        if (!dup) {
            expect(dup.error().kind() == cx::fs::FileErrorCode::open_failed,
                   "create_new failure reports open_failed");
        }
        auto check_preserved = cx::fs::open_read(src_path);
        expect(check_preserved.has_value(), "existing target remains readable after create_new failure");
        if (check_preserved) {
            std::array<std::byte, 4> scratch{};
            auto got = cx::io::read_bytes(*check_preserved, scratch);
            expect(got.has_value(), "reading preserved target succeeds");
            if (got) {
                const cx::Buffer &buf = *got;
                expect(bytes_equal(buf.bytes(), payload),
                       "failed create_new preserved original file bytes intact");
            }
            auto cl = check_preserved->close();
            expect(cl.has_value(), "close preserved target succeeds");
        }
        // Invalid WriteMode value (static_cast<WriteMode>(255)) MUST fail with
        // invalid_write_mode before I/O, preserving existing target bytes and
        // never creating a new empty target.
        const auto bad_mode = static_cast<cx::fs::WriteMode>(255);
        auto bad_existing = cx::fs::open_write(src_path, bad_mode);
        expect(!bad_existing.has_value(), "invalid WriteMode fails on existing target");
        if (!bad_existing) {
            expect(bad_existing.error().kind() == cx::fs::FileErrorCode::invalid_write_mode &&
                       bad_existing.error().operation_id() == cx::fs::FileOperation::open_write &&
                       bad_existing.error().code() == "cx.fs.invalid_write_mode",
                   "invalid WriteMode reports cx.fs.invalid_write_mode");
        }
        auto verify_untruncated = cx::fs::open_read(src_path);
        expect(verify_untruncated.has_value(),
               "existing target remains readable after invalid WriteMode");
        if (verify_untruncated) {
            std::array<std::byte, 4> scratch{};
            auto got = cx::io::read_bytes(*verify_untruncated, scratch);
            expect(got.has_value(), "reading existing target after invalid WriteMode succeeds");
            if (got) {
                const cx::Buffer &buf = *got;
                expect(bytes_equal(buf.bytes(), payload),
                       "invalid WriteMode did not truncate or modify existing file bytes");
            }
            auto cl = verify_untruncated->close();
            expect(cl.has_value(), "close after invalid WriteMode preservation check succeeds");
        }

        auto bad_new = cx::fs::open_write(invalid_mode_path, bad_mode);
        expect(!bad_new.has_value(), "invalid WriteMode fails on nonexistent target");
        if (!bad_new) {
            expect(bad_new.error().kind() == cx::fs::FileErrorCode::invalid_write_mode,
                   "invalid WriteMode on nonexistent target reports invalid_write_mode");
        }
        auto verify_not_created = cx::fs::open_read(invalid_mode_path);
        expect(!verify_not_created.has_value(),
               "invalid WriteMode must not create an empty new file");
    }

    // 3. File -> File io::transfer with tiny scratch, read_text + size bound, wrong mode on read File.
    {
        auto in_res = cx::fs::open_read(src_path);
        auto out_res = cx::fs::open_write(dst_path, cx::fs::WriteMode::create_new);
        expect(in_res.has_value() && out_res.has_value(), "open src for read and dst create_new");
        if (in_res && out_res) {
            // Wrong-mode write and flush on read File fail with wrong_mode.
            auto bad_w = in_res->write_some(payload);
            expect(!bad_w.has_value(), "write_some on read File fails");
            if (!bad_w) {
                expect(bad_w.error().kind() == cx::fs::FileErrorCode::wrong_mode,
                       "write_some on read File reports wrong_mode");
            }
            auto bad_f = in_res->flush();
            expect(!bad_f.has_value(), "flush on read File fails");
            if (!bad_f) {
                expect(bad_f.error().kind() == cx::fs::FileErrorCode::wrong_mode,
                       "flush on read File reports wrong_mode");
            }

            // Zero-length read does not probe EOF or advance.
            auto zr = in_res->read_some(cx::MutableBytes{});
            expect(zr.has_value(), "zero-length read_some succeeds");
            if (zr) {
                expect(zr->count == 0 && !zr->eof, "zero-length read_some returns {0, false}");
            }

            std::array<std::byte, 3> tiny_scratch{};
            auto xfer = cx::io::transfer(*in_res, *out_res, tiny_scratch);
            expect(xfer.has_value(), "File -> File io::transfer succeeds");
            if (xfer) {
                expect(xfer->consumed == payload.size() && xfer->accepted == payload.size() &&
                           xfer->completion == cx::io::TransferCompletion::eof,
                       "File -> File transfer copied exact byte count");
            }

            auto c1 = out_res->close();
            auto c2 = in_res->close();
            expect(c1.has_value() && c2.has_value(), "both File endpoints close cleanly");
        }

        // Verify destination content via io::read_text (preserves embedded NUL + UTF-8).
        auto verify_in = cx::fs::open_read(dst_path);
        expect(verify_in.has_value(), "open copied file for read_text verification");
        if (verify_in) {
            std::array<std::byte, 3> scratch{};
            auto txt = cx::io::read_text(*verify_in, scratch, {.max_bytes = 64});
            expect(txt.has_value(), "io::read_text from File succeeds");
            if (txt) {
                expect(txt->byte_size() == payload.size(), "read_text byte_size matches");
                expect(txt->code_points() == 10, "read_text code_points == 10");
                expect(txt->utf8() == std::string_view(payload_str),
                       "read_text exact UTF-8 + embedded NUL content matches");
            }
            auto cl = verify_in->close();
            expect(cl.has_value(), "close after EOF read succeeds");
        }

        // Verify io::read_text size bound enforced on File reader.
        auto bounded_in = cx::fs::open_read(dst_path);
        expect(bounded_in.has_value(), "open copied file for bounded read_text test");
        if (bounded_in) {
            std::array<std::byte, 3> scratch{};
            auto over = cx::io::read_text(*bounded_in, scratch, {.max_bytes = 4});
            expect(!over.has_value(), "io::read_text enforces max_bytes=4 on File");
            if (!over) {
                expect(over.error().reason == cx::io::ReadFailure::limit_exceeded &&
                           over.error().consumed == 5 && over.error().progressKnown,
                       "bounded read_text reports limit_exceeded with consumed=5");
            }
            auto cl = bounded_in->close();
            expect(cl.has_value(), "close after bounded failure succeeds");
        }
    }

    // 4. WriteMode::append and WriteMode::truncate (immediate truncation on open) + empty file EOF.
    {
        auto app_res = cx::fs::open_write(dst_path, cx::fs::WriteMode::append);
        expect(app_res.has_value(), "open_write append succeeds on existing file");
        if (app_res) {
            const auto suffix = bytes_from_sv("+END");
            auto wr = cx::io::write_all(*app_res, suffix);
            expect(wr.has_value(), "io::write_all appends suffix");
            auto cl = app_res->close();
            expect(cl.has_value(), "close appended file succeeds");
        }

        auto check_app = cx::fs::open_read(dst_path);
        expect(check_app.has_value(), "open appended file for verification");
        if (check_app) {
            std::array<std::byte, 5> scratch{};
            auto got = cx::io::read_bytes(*check_app, scratch);
            expect(got.has_value(), "read_bytes after append succeeds");
            if (got) {
                std::string expected_str = payload_str + "+END";
                const cx::Buffer &buf = *got;
                expect(bytes_equal(buf.bytes(), bytes_from_sv(expected_str)),
                       "append preserved prior bytes and appended suffix");
            }
            auto cl = check_app->close();
            expect(cl.has_value(), "close after append read succeeds");
        }

        // Truncate immediately zeroes target even with zero writes before close.
        auto tr_res = cx::fs::open_write(dst_path, cx::fs::WriteMode::truncate);
        expect(tr_res.has_value(), "open_write truncate succeeds");
        if (tr_res) {
            auto cl = tr_res->close();
            expect(cl.has_value(), "close immediately after truncate succeeds");
        }

        auto empty_in = cx::fs::open_read(dst_path);
        expect(empty_in.has_value(), "open truncated empty file succeeds");
        if (empty_in) {
            // Empty read_some does not probe EOF even on an empty file.
            auto zr = empty_in->read_some(cx::MutableBytes{});
            expect(zr.has_value(), "empty read on 0-byte file succeeds");
            if (zr) {
                expect(zr->count == 0 && !zr->eof, "empty read on 0-byte file does not infer EOF");
            }
            std::array<std::byte, 4> buf{};
            auto r1 = empty_in->read_some(buf);
            expect(r1.has_value(), "nonempty read on 0-byte file succeeds");
            if (r1) {
                expect(r1->count == 0 && r1->eof, "nonempty read on 0-byte file reports EOF");
            }
            auto r2 = empty_in->read_some(buf);
            expect(r2.has_value(), "repeated read at EOF succeeds");
            if (r2) {
                expect(r2->count == 0 && r2->eof, "repeated read at EOF keeps reporting EOF");
            }
            auto cl = empty_in->close();
            expect(cl.has_value(), "close empty file succeeds");
        }
    }

    // 5. Move semantics: transferred ownership and moved-from source inactive.
    {
        auto f_res = cx::fs::open_read(src_path);
        expect(f_res.has_value(), "open src_path for move test");
        if (f_res) {
            cx::fs::File f1 = std::move(*f_res);
            expect(f1.is_open(), "move-constructed File is open");

            cx::fs::File f2(std::move(f1));
            expect(f2.is_open(), "second move-constructed File is open");
#ifndef CX_FILE_STRICT_TEST
            // In ordinary C++23, moved-from File is explicitly closed/inactive.
            // Under CXC Strict, reading a moved-from owner before reinitialization
            // is intentionally rejected (CX2002).
            expect(!f1.is_open(), "moved-from File is closed/inactive");

            std::array<std::byte, 4> moved_buf{};
            auto moved_from_read = f1.read_some(moved_buf);
            expect(!moved_from_read.has_value(), "read on moved-from File fails");
            if (!moved_from_read) {
                expect(moved_from_read.error().kind() == cx::fs::FileErrorCode::closed,
                       "moved-from File reports closed");
            }
#endif
            // Reinitializing moved-from File works in both ordinary and Strict modes.
            f1 = cx::fs::File{};
            expect(!f1.is_open(), "reinitialized default File is closed");

            std::array<std::byte, 4> buf{};
            cx::fs::File f3;
            expect(!f3.is_open(), "default-constructed File is closed");
            f3 = std::move(f2);
            expect(f3.is_open(), "move-assignment transfers ownership");
#ifndef CX_FILE_STRICT_TEST
            expect(!f2.is_open(), "move-assigned-from File is closed/inactive");
#endif

            auto got = cx::io::read_bytes(f3, buf);
            expect(got.has_value(), "read_bytes via move-assigned File succeeds");
            if (got) {
                const cx::Buffer &b = *got;
                expect(bytes_equal(b.bytes(), payload), "moved File reads intact content");
            }
            auto cl = f3.close();
            expect(cl.has_value(), "close moved File succeeds");
        }
    }

    // Clean up only the individual task-owned temp files.
    remove_if_present(src_path);
    remove_if_present(dst_path);
    remove_if_present(invalid_mode_path);

    if (failures != 0) {
        std::cerr << "TOTAL FAILURES: " << failures << '\n';
        return 1;
    }
    std::cout << "CORE_FILE_STDIO_OK\n";
    return 0;
}
