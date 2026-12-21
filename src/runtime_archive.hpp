// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include <charconv>
#include <cstdint>
#include <string_view>

namespace cx {
// The x86-64 CXC runtime is built as a small, indexed GNU archive on both
// platforms. Inspect the linker's symbol table, never strings from debug
// sections or undefined references in a member. A file digest alone cannot
// tell whether the producer shipped a coherent combination of ABI and headers.
inline void check_runtime_exports(const Path &file,
                                  std::initializer_list<std::string_view> required,
                                  bool waits = false,
                                  std::initializer_list<std::string_view> wait_symbols = {}) {
    auto bad = [&] {
        fail("runtime", "invalid CXC runtime archive index in " + u8(file.filename()));
    };
    constexpr size_t header = 60;
    constexpr size_t start = 8 + header;
    const auto data = read(file);
    const std::string_view bytes(data);
    if (bytes.size() < start || !bytes.starts_with("!<arch>\n/               ") ||
        bytes.substr(start - 2, 2) != "\x60\n")
        bad();
    const auto field = bytes.substr(8 + 48, 10);
    size_t length = 0;
    const auto [p, error] = std::from_chars(field.data(), field.data() + field.size(), length);
    if (error != std::errc{} ||
        field.find_first_not_of(' ', p - field.data()) != std::string_view::npos || length < 4 ||
        length > bytes.size() - start)
        bad();
    auto index = bytes.substr(start, length);
    auto word = [&](size_t at) {
        std::uint32_t result = 0;
        for (size_t i = 0; i < 4; ++i)
            result = (result << 8) | static_cast<unsigned char>(index[at + i]);
        return size_t(result);
    };
    auto count = word(0);
    if (count > (length - 4) / 4)
        bad();
    size_t pos = 4 + 4 * count;
    std::set<std::string_view> exports;
    for (size_t i = 0; i < count; ++i) {
        const auto at = word(4 + 4 * i);
        if (at < start + length || (at & 1) || at > bytes.size() - header ||
            bytes.substr(at + header - 2, 2) != "\x60\n")
            bad();
        auto end = index.find('\0', pos);
        if (end == std::string_view::npos || end == pos)
            bad();
        exports.emplace(index.substr(pos, end - pos));
        pos = end + 1;
    }
    for (auto symbol : required)
        if (!exports.contains(symbol))
            fail("runtime", "cxlibcpp requires " + string(symbol) + " in " + u8(file.filename()) +
                                ". Install the runtime, headers and CXC from the same SDK.");
    for (auto symbol : wait_symbols)
        if (exports.contains(symbol) != waits)
            fail("runtime", "CXC condition-variable profile mismatch for " + string(symbol) +
                                " in " + u8(file.filename()) +
                                ". Install the runtime, headers and CXC from the same SDK.");
}
inline void check_cxlib_abi(const Path &libs, bool waits) {
    check_runtime_exports(libs / "libcxcabi.a",
                          {"_ZSt9terminatev", "_ZSt13get_terminatev", "_ZSt13set_terminatePFvvE",
                           "__cxa_guard_acquire", "__cxa_guard_abort", "__cxa_guard_release",
                           "__cxa_atexit", "__cxa_finalize", "__cxa_pure_virtual", "__cxa_deleted_virtual",
                           "__cxa_thread_atexit", "cxcabi_finish_tls"},
                          waits, {"cxcabi_after_tls"});
    check_runtime_exports(libs / "libcxlibcpp.a",
                          {"_ZSt15get_new_handlerv", "_ZSt15set_new_handlerPFvvE", "_ZSt7nothrow",
                           "_ZdlPv", "_ZdaPv"},
                          waits,
                          {"_ZN2cx6detail4parkERNS0_9wait_nodeENS0_10wait_timerE",
                           "_ZN2cx6detail6notifyERNS0_10wait_queueEb",
                           "_ZN2cx6detail7enqueueERNS0_10wait_queueERNS0_9wait_nodeEPKv",
                           "_ZN2cx6detail12monotonic_nsEv", "_ZN2cx6detail12timed_wait32EPKjjy"});
    check_runtime_exports(libs / "libcxlibc.a",
                          {"memcpy", "memmove", "memset", "memcmp", "memchr", "strlen", "wcslen",
                           "wmemcpy", "wmemmove", "wmemset", "wmemcmp", "wmemchr", "malloc",
                           "free", "realloc", "calloc", "aligned_alloc", "_Exit", "quick_exit"});
    check_runtime_exports(libs / "libcxcrt.a",
                          {"cxcrt_allocate", "cxcrt_deallocate", "cxcrt_exit", "cxcrt_write",
                           "cxcrt_wait32", "cxcrt_wake32", "cxcrt_launch", "cxcrt_join",
                           "cxcrt_thread_id", "cxcrt_detach", "cxcrt_hardware_concurrency",
                           "__divti3", "__udivti3", "__modti3", "__umodti3"});
    check_runtime_exports(libs / "libcxcunwind.a", {"cxcunwind_capture"});
}
} // namespace cx
