// SPDX-License-Identifier: Apache-2.0
#include <cx/core.hpp>
#include <cx/fs/file.hpp>

// Verify platform headers and Win32 macros do not leak from cx/fs/file.hpp.
#if defined(WIN32_LEAN_AND_MEAN) || defined(MAX_PATH) || defined(CreateFile) || defined(INVALID_HANDLE_VALUE)
#error "Win32 macros leaked into consumers of cx/fs/file.hpp"
#endif

#include <array>
#include <cstddef>
#include <cstdint>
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

bool write_file_bytes(const cx::Path &p, cx::Bytes data) {
    auto wf = cx::fs::open_write(p, cx::fs::WriteMode::create_new);
    if (!wf)
        return false;
    auto wr = cx::io::write_all(*wf, data);
    if (!wr)
        return false;
    auto fl = wf->flush();
    if (!fl)
        return false;
    auto cl = wf->close();
    return cl.has_value();
}

} // namespace

int main() {
    static_assert(sizeof(cx::Error) == 2);
    static_assert(!std::is_default_constructible_v<cx::fs::FileIdentity>);
    static_assert(std::is_trivially_copyable_v<cx::fs::FileIdentity>);
    static_assert(std::is_same_v<decltype(std::declval<const cx::fs::FileIdentity &>().domain()),
                                 cx::fs::FileIdentityDomain>);
    static_assert(std::is_same_v<decltype(std::declval<const cx::fs::FileIdentity &>().volume()),
                                 std::uint64_t>);
    static_assert(std::is_same_v<decltype(std::declval<const cx::fs::FileIdentity &>().file_id()),
                                 std::array<std::byte, 16>>);
    static_assert(cx::fs::FileError(cx::fs::FileErrorCode::identity_failed,
                                    cx::fs::FileOperation::identity)
                      .code() == "cx.fs.identity_failed");
    static_assert(cx::fs::FileError(cx::fs::FileErrorCode::identity_unsupported,
                                    cx::fs::FileOperation::identity)
                      .code() == "cx.fs.identity_unsupported");
    static_assert(cx::fs::FileError(cx::fs::FileErrorCode::closed,
                                    cx::fs::FileOperation::identity)
                      .operation() == "File::identity");

    int failures = 0;
    auto expect = [&](bool cond, std::string_view msg) { check(failures, cond, msg); };

    // 1. Default-constructed closed File fails identity() with closed and no native call.
    {
        const cx::fs::File closed_file{};
        auto id_res = closed_file.identity();
        expect(!id_res.has_value(), "closed default File::identity fails");
        if (!id_res) {
            expect(id_res.error().kind() == cx::fs::FileErrorCode::closed &&
                       id_res.error().operation_id() == cx::fs::FileOperation::identity,
                   "closed File::identity reports closed/identity");
        }
    }

    // Prepare task-owned temp files under build/file-identity/temp.
    auto dir_res = cx::Path::from_utf8("build/file-identity/temp");
    expect(dir_res.has_value(), "temp dir Path::from_utf8 succeeds");
    if (!dir_res)
        return 1;
    std::error_code mk_ec;
    std::filesystem::create_directories(dir_res->native(), mk_ec);
    expect(!mk_ec, "create_directories build/file-identity/temp succeeds");

    auto name_a = cx::Path::from_utf8("alpha_测试.bin");
    auto name_b = cx::Path::from_utf8("beta_对比.bin");
    auto name_link = cx::Path::from_utf8("alpha_link.bin");
    auto name_ren = cx::Path::from_utf8("alpha_renamed.bin");
    if (!name_a || !name_b || !name_link || !name_ren)
        return 1;

    auto pa_res = dir_res->join(*name_a);
    auto pb_res = dir_res->join(*name_b);
    auto pl_res = dir_res->join(*name_link);
    auto pr_res = dir_res->join(*name_ren);
    if (!pa_res || !pb_res || !pl_res || !pr_res)
        return 1;

    const cx::Path &path_a = *pa_res;
    const cx::Path &path_b = *pb_res;
    const cx::Path &path_link = *pl_res;
    const cx::Path &path_ren = *pr_res;

    remove_if_present(path_a);
    remove_if_present(path_b);
    remove_if_present(path_link);
    remove_if_present(path_ren);

    const auto payload = bytes_from_sv("0123456789ABCDEF");
    expect(write_file_bytes(path_a, payload), "create alpha file");
    expect(write_file_bytes(path_b, payload), "create beta file with identical content");

    // 2. Two independent opens of same file compare equal; different file compares unequal.
    {
        auto f1 = cx::fs::open_read(path_a);
        auto f2 = cx::fs::open_read(path_a);
        auto fb = cx::fs::open_read(path_b);
        expect(f1.has_value() && f2.has_value() && fb.has_value(),
               "open alpha twice and beta once");
        if (f1 && f2 && fb) {
            auto id1 = f1->identity();
            auto id2 = f2->identity();
            auto idb = fb->identity();
            expect(id1.has_value() && id2.has_value() && idb.has_value(),
                   "identity queries succeed on open read handles");
            if (id1 && id2 && idb) {
#ifdef _WIN32
                expect(id1->domain() == cx::fs::FileIdentityDomain::windows_file_id_128,
                       "Windows identity uses windows_file_id_128 domain");
#else
                expect(id1->domain() == cx::fs::FileIdentityDomain::posix_dev_ino,
                       "POSIX identity uses posix_dev_ino domain");
#endif
                expect(*id1 == *id2, "two independent opens of same file compare equal");
                expect(*id1 != *idb, "distinct files with identical content compare unequal");
            }

            // 3. Hardlink to same file compares equal when host filesystem supports hardlinks.
            std::error_code hl_ec;
            std::filesystem::create_hard_link(path_a.native(), path_link.native(), hl_ec);
            if (!hl_ec) {
                auto fl = cx::fs::open_read(path_link);
                expect(fl.has_value(), "open hardlink succeeds");
                if (fl && id1) {
                    auto idl = fl->identity();
                    expect(idl.has_value(), "hardlink identity query succeeds");
                    if (idl) {
                        expect(*idl == *id1, "hardlink and original compare equal");
                    }
                    auto cl = fl->close();
                    expect(cl.has_value(), "close hardlink succeeds");
                }
                std::cout << "HARDLINK_VERIFIED=1\n";
            } else {
                std::cout << "HARDLINK_HOST_UNSUPPORTED=" << hl_ec.value() << '\n';
            }

            // 4. Read handle vs write handle to same file (when concurrent open is permitted).
            auto fw = cx::fs::open_write(path_a, cx::fs::WriteMode::append);
            if (fw) {
                auto idw = fw->identity();
                expect(idw.has_value(), "write-mode handle identity query succeeds");
                if (idw && id1) {
                    expect(*idw == *id1, "read and write handles to same file compare equal");
                }
                auto clw = fw->close();
                expect(clw.has_value(), "close write handle succeeds");
                std::cout << "READ_VS_WRITE_VERIFIED=1\n";
            } else {
                std::cout << "READ_VS_WRITE_HOST_UNSUPPORTED=1\n";
            }

            // 5. Query does not disturb cursor or buffered content (read part, query, read rest).
            std::array<std::byte, 5> head{};
            auto r_head = cx::io::read_exact(*f1, head);
            expect(r_head.has_value(), "read first 5 bytes succeeds");
            if (r_head) {
                expect(*r_head == 5 && bytes_equal(head, bytes_from_sv("01234")),
                       "first 5 bytes match 01234");
            }
            auto id_mid = f1->identity();
            expect(id_mid.has_value(), "mid-read identity query succeeds");
            if (id_mid && id1) {
                expect(*id_mid == *id1, "mid-read identity unchanged");
            }
            std::array<std::byte, 4> scratch{};
            auto tail = cx::io::read_bytes(*f1, scratch);
            expect(tail.has_value(), "read remaining bytes after identity() succeeds");
            if (tail) {
                const cx::Buffer &buf = *tail;
                expect(bytes_equal(buf.bytes(), bytes_from_sv("56789ABCDEF")),
                       "identity() preserved cursor and remaining 11 bytes");
            }

            // 6. Query after explicit close returns typed closed error.
            auto c1 = f1->close();
            expect(c1.has_value(), "close f1 succeeds");
            auto after_close = f1->identity();
            expect(!after_close.has_value(), "identity() after close fails");
            if (!after_close) {
                expect(after_close.error().kind() == cx::fs::FileErrorCode::closed &&
                           after_close.error().operation_id() == cx::fs::FileOperation::identity,
                       "identity() after close reports closed");
            }

            // 7. Moved-from File identity check (ordinary mode only per Strict policy).
            cx::fs::File moved_f(std::move(*f2));
            auto moved_id = moved_f.identity();
            expect(moved_id.has_value(), "moved-to File::identity succeeds");
            if (moved_id && id1) {
                expect(*moved_id == *id1, "moved-to File keeps same identity");
            }
#ifndef CX_FILE_IDENTITY_STRICT_TEST
            auto src_id = f2->identity();
            expect(!src_id.has_value(), "moved-from File::identity fails in ordinary mode");
            if (!src_id) {
                expect(src_id.error().kind() == cx::fs::FileErrorCode::closed,
                       "moved-from File::identity reports closed");
            }
#endif
            auto c2 = moved_f.close();
            auto cb = fb->close();
            expect(c2.has_value() && cb.has_value(), "close moved_f and fb succeed");
        }
    }

    // Remove hardlink before rename check.
    remove_if_present(path_link);

    // 8. Rename preserves identity of live handle (or reports honest Windows CRT share restriction).
    {
        auto live = cx::fs::open_read(path_a);
        expect(live.has_value(), "open alpha for rename test");
        if (live) {
            auto id_before = live->identity();
            expect(id_before.has_value(), "identity before rename succeeds");
            std::error_code ren_ec;
            std::filesystem::rename(path_a.native(), path_ren.native(), ren_ec);
            if (!ren_ec) {
                auto id_after = live->identity();
                expect(id_after.has_value(), "live handle identity after rename succeeds");
                if (id_before && id_after) {
                    expect(*id_after == *id_before,
                           "rename preserves identity of live open handle");
                }
                auto reopened = cx::fs::open_read(path_ren);
                expect(reopened.has_value(), "open renamed path succeeds");
                if (reopened && id_before) {
                    auto id_reopen = reopened->identity();
                    expect(id_reopen.has_value(), "reopened renamed path identity succeeds");
                    if (id_reopen) {
                        expect(*id_reopen == *id_before,
                               "reopened renamed path matches original live identity");
                    }
                    auto cr = reopened->close();
                    expect(cr.has_value(), "close reopened renamed file succeeds");
                }
                auto cl = live->close();
                expect(cl.has_value(), "close live handle succeeds");
                std::cout << "LIVE_RENAME_VERIFIED=1\n";
            } else {
                // On Windows, C stdio _wfopen opens without FILE_SHARE_DELETE, so
                // renaming an open handle fails at the OS sharing layer. Verify
                // live handle identity remained intact, then verify rename after close.
                auto id_still = live->identity();
                expect(id_still.has_value(), "identity remains valid after rejected live rename");
                if (id_before && id_still) {
                    expect(*id_still == *id_before, "identity unchanged after rejected rename");
                }
                auto cl = live->close();
                expect(cl.has_value(), "close before post-close rename succeeds");
                std::cout << "LIVE_RENAME_HOST_UNSUPPORTED=" << ren_ec.value() << '\n';

                std::error_code ren2_ec;
                std::filesystem::rename(path_a.native(), path_ren.native(), ren2_ec);
                expect(!ren2_ec, "post-close rename succeeds");
                if (!ren2_ec) {
                    auto reopened = cx::fs::open_read(path_ren);
                    expect(reopened.has_value(), "open renamed path after close succeeds");
                    if (reopened && id_before) {
                        auto id_reopen = reopened->identity();
                        expect(id_reopen.has_value(), "identity on renamed file succeeds");
                        if (id_reopen) {
                            expect(*id_reopen == *id_before,
                                   "rename preserves file identity across close/reopen");
                        }
                        auto cr = reopened->close();
                        expect(cr.has_value(), "close renamed file succeeds");
                    }
                    std::cout << "POST_CLOSE_RENAME_ID_PRESERVED=1\n";
                }
            }
        }
    }

    // Clean up only the individual task-owned temp files (never recursive delete).
    remove_if_present(path_a);
    remove_if_present(path_b);
    remove_if_present(path_link);
    remove_if_present(path_ren);

    if (failures != 0) {
        std::cerr << "TOTAL FAILURES: " << failures << '\n';
        return 1;
    }
    std::cout << "CORE_FILE_IDENTITY_OK\n";
    return 0;
}
