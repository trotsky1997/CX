#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "bounded.hpp"
#include <algorithm>
#include <optional>
#include <cstdint>
#include <cstdio>
#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <filesystem>
#include <string>
#include <string_view>
#include <stop_token>
#include <utility>
#include <vector>
#include <fcntl.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <io.h>
#include <process.h>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif
#if defined(__linux__)
#include <sys/syscall.h>
#endif

namespace cx::core {
using Path = std::filesystem::path;
using Bytes = std::vector<std::byte>;
using ByteView = std::span<const std::byte>;
struct Limits {
    std::size_t bytes = 16 * 1024 * 1024;
    unsigned depth = 64, errors = 32;
};
struct Control {
    std::optional<std::chrono::steady_clock::time_point> deadline{};
    std::stop_token stop{};
    [[nodiscard]] Result<void> check() const noexcept {
        if (stop.stop_requested()) return std::unexpected(Error{Errc::cancelled});
        if (deadline && std::chrono::steady_clock::now() >= *deadline)
            return std::unexpected(Error{Errc::timeout});
        return {};
    }
};
[[nodiscard]] inline bool valid_utf8(std::string_view s) noexcept {
    std::size_t i = 0;
    while (i < s.size()) {
        unsigned char first = s[i++];
        if (first < 128) continue;
        if (first < 0xc2 || first > 0xf4) return false;
        unsigned n = first < 0xe0 ? 1 : first < 0xf0 ? 2 : 3;
        if (n > s.size() - i) return false;
        unsigned char second = s[i];
        if ((first == 0xe0 && second < 0xa0) || (first == 0xed && second >= 0xa0) ||
            (first == 0xf0 && second < 0x90) || (first == 0xf4 && second >= 0x90))
            return false;
        while (n--) if ((s[i++] & 0xc0) != 0x80) return false;
    }
    return true;
}
namespace detail {
inline bool valid_path(const Path& p) {
    return !p.empty() && p.native().find(Path::value_type{}) == Path::string_type::npos;
}
inline int close_fd(int fd) noexcept {
#ifdef _WIN32
    return _close(fd);
#else
    return ::close(fd);
#endif
}
struct Handle {
    int fd = -1;
    explicit Handle(int f) : fd(f) {}
    Handle(Handle&& h) noexcept : fd(std::exchange(h.fd,-1)) {}
    ~Handle() { if (fd >= 0) close_fd(fd); }
};
inline auto io_error() { return std::unexpected(Error{Errc::io, errno}); }
} // namespace detail

enum class Mode { replace, create_new, append };
struct WriteOptions { Mode mode = Mode::replace; Control control{}; bool fast = true; };
struct Receipt {
    std::uint64_t bytes;
    bool accelerated = false;
    // Largest live payload in CX's own transfer buffer. Excludes caller-owned
    // input, unused buffer capacity and kernel pages.
    std::size_t peak_buffered = 0;
};
struct WriteError { Error cause; std::uint64_t confirmed; bool committed; };
using Written = std::expected<Receipt, WriteError>;

class Input {
    detail::Handle handle_;
    explicit Input(int f) : handle_(f) {}
    friend class File;
    friend Written transfer(Input&, class Output&, Control, bool);
    friend Written write(const Path&, Input&&, WriteOptions);
public:
    Input(Input&&) noexcept = default;
    [[nodiscard]] Result<std::size_t> read(std::span<std::byte> out, Control ctl = {}) & {
        if (handle_.fd < 0) return std::unexpected(Error{Errc::closed});
        for (;;) {
            if (auto ok = ctl.check(); !ok) return std::unexpected(ok.error());
            if (out.empty()) return 0;
            auto n = static_cast<unsigned>(std::min<std::size_t>(out.size(), 1u << 20));
#ifdef _WIN32
            auto got = _read(handle_.fd, out.data(), n);
#else
            auto got = ::read(handle_.fd, out.data(), n);
#endif
            if (got >= 0) return static_cast<std::size_t>(got);
            if (errno != EINTR) return detail::io_error();
        }
    }
    [[nodiscard]] Result<Bytes> bytes(Limits limit = {}) && {
        Input src(std::move(*this));
        Bytes data;
        std::array<std::byte,16384> block;
        for (;;) {
            // At the limit read only the single byte needed to distinguish EOF.
            auto remaining = limit.bytes - data.size();
            auto request = remaining < block.size() ? remaining + 1 : block.size();
            auto n = src.read(std::span(block).first(request));
            if (!n) return std::unexpected(n.error());
            if (!*n) return data;
            if (*n > limit.bytes - data.size()) return std::unexpected(Error{Errc::limit});
            data.insert(data.end(), block.begin(), block.begin() + *n);
        }
    }
    [[nodiscard]] Result<std::string> text(Limits limit = {}) && {
        auto b = std::move(*this).bytes(limit);
        if (!b) return std::unexpected(b.error());
        if (b->empty()) return std::string{};
        std::string s(reinterpret_cast<const char*>(b->data()), b->size());
        if (!valid_utf8(s)) return std::unexpected(Error{Errc::invalid_utf8});
        return s;
    }
};

class File {
    Path path_;
public:
    explicit File(Path path) : path_(std::move(path)) {}
    const Path& path() const & noexcept { return path_; }
    const Path& path() const && = delete;
    [[nodiscard]] Result<Input> open() const {
        if (!detail::valid_path(path_)) return std::unexpected(Error{Errc::invalid_path});
#ifdef _WIN32
        int fd = _wopen(path_.c_str(), _O_RDONLY | _O_BINARY | _O_NOINHERIT);
#else
        int fd = ::open(path_.c_str(), O_RDONLY | O_CLOEXEC);
#endif
        if (fd < 0) return detail::io_error();
        return Input(fd);
    }
    [[nodiscard]] Result<Bytes> bytes(Limits limit = {}) const {
        auto in = open();
        if (!in) return std::unexpected(in.error());
        return std::move(*in).bytes(limit);
    }
    [[nodiscard]] Result<std::string> text(Limits limit = {}) const {
        auto in = open();
        if (!in) return std::unexpected(in.error());
        return std::move(*in).text(limit);
    }
    template<class T> [[nodiscard]] auto json(Limits limit = {}) const;
};
[[nodiscard]] inline File file(Path p) { return File(std::move(p)); }

class Output {
    detail::Handle handle_;
    explicit Output(int f) : handle_(f) {}
    friend Written transfer(Input&, Output&, Control, bool);
public:
    Output(Output&&) noexcept = default;
    [[nodiscard]] static Result<Output> open(const Path& dest, bool append = false) {
        if (!detail::valid_path(dest)) return std::unexpected(Error{Errc::invalid_path});
#ifdef _WIN32
        int fd = _wopen(dest.c_str(), _O_WRONLY | _O_CREAT | _O_BINARY | _O_NOINHERIT |
                        (append ? _O_APPEND : _O_EXCL), _S_IREAD | _S_IWRITE);
#else
        int fd = ::open(dest.c_str(), O_WRONLY | O_CREAT | O_CLOEXEC | O_NOFOLLOW |
                        (append ? O_APPEND : O_EXCL), 0600);
#endif
        if (fd < 0) return detail::io_error();
        return Output(fd);
    }
    [[nodiscard]] Result<std::size_t> write(ByteView bytes, Control ctl = {}) & {
        if (handle_.fd < 0) return std::unexpected(Error{Errc::closed});
        for (;;) {
            if (auto ok = ctl.check(); !ok) return std::unexpected(ok.error());
            if (bytes.empty()) return 0;
            auto n = static_cast<unsigned>(std::min<std::size_t>(bytes.size(), 1u << 20));
#ifdef _WIN32
            auto sent = _write(handle_.fd, bytes.data(), n);
#else
            auto sent = ::write(handle_.fd, bytes.data(), n);
#endif
            if (sent > 0) return static_cast<std::size_t>(sent);
            if (sent == 0) return std::unexpected(Error{Errc::io, EIO});
            if (errno != EINTR) return detail::io_error();
        }
    }
    [[nodiscard]] Result<void> finish() && {
        if (handle_.fd < 0) return std::unexpected(Error{Errc::closed});
        if (detail::close_fd(std::exchange(handle_.fd,-1)) != 0) return detail::io_error();
        return {};
    }
};

namespace detail {
inline Written failure(Error e, std::uint64_t n = 0, bool visible = false) {
    return std::unexpected(WriteError{e, n, visible});
}
inline Written drain(Output& dst, ByteView bytes, Control ctl, Receipt pos = {}) {
    while (!bytes.empty()) {
        auto n = dst.write(bytes, ctl);
        if (!n) return failure(n.error(), pos.bytes);
        pos.bytes += *n;
        bytes = bytes.subspan(*n);
    }
    return pos;
}
#ifdef _WIN32
inline Result<bool> identical_native(HANDLE src, HANDLE dst) {
    BY_HANDLE_FILE_INFORMATION a{}, b{};
    if (!GetFileInformationByHandle(src, &a) || !GetFileInformationByHandle(dst, &b))
        return std::unexpected(Error{Errc::io, static_cast<int>(GetLastError())});
    return a.dwVolumeSerialNumber == b.dwVolumeSerialNumber &&
        a.nFileIndexHigh == b.nFileIndexHigh && a.nFileIndexLow == b.nFileIndexLow;
}
#endif
inline Result<bool> identical(int src, int dst) {
    if (src < 0 || dst < 0) return std::unexpected(Error{Errc::closed});
#ifdef _WIN32
    return identical_native(reinterpret_cast<HANDLE>(_get_osfhandle(src)),
                            reinterpret_cast<HANDLE>(_get_osfhandle(dst)));
#else
    struct stat a{}, b{};
    if (fstat(src, &a) || fstat(dst, &b)) return io_error();
    return a.st_dev == b.st_dev && a.st_ino == b.st_ino;
#endif
}

// Check the open source against the final destination before creating the
// staging file. Comparing to the staging handle alone misses self-copies.
inline Result<bool> identical(int src, const Path& dest) {
    if (src < 0) return std::unexpected(Error{Errc::closed});
#ifdef _WIN32
    HANDLE target = CreateFileW(dest.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE |
        FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (target == INVALID_HANDLE_VALUE) {
        auto code = GetLastError();
        if (code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND) return false;
        return std::unexpected(Error{Errc::io, static_cast<int>(code)});
    }
    auto same = identical_native(reinterpret_cast<HANDLE>(_get_osfhandle(src)), target);
    CloseHandle(target);
    return same;
#else
    struct stat a{}, b{};
    if (::fstat(src, &a)) return io_error();
    if (::stat(dest.c_str(), &b)) {
        if (errno == ENOENT) return false;
        return io_error();
    }
    return a.st_dev == b.st_dev && a.st_ino == b.st_ino;
#endif
}
} // namespace detail

[[nodiscard]] inline Written transfer(Input& src, Output& dst, Control ctl = {}, bool fast = true) {
    if (auto ok = ctl.check(); !ok) return detail::failure(ok.error());
    auto same = detail::identical(src.handle_.fd, dst.handle_.fd);
    if (!same) return detail::failure(same.error());
    if (*same) return detail::failure({Errc::same_file});
    Receipt pos{};
#if defined(__linux__) && defined(SYS_copy_file_range)
    while (fast) {
        if (auto ok = ctl.check(); !ok) return detail::failure(ok.error(), pos.bytes);
        auto n = ::syscall(SYS_copy_file_range, src.handle_.fd, nullptr, dst.handle_.fd,
                           nullptr, 1u << 20, 0);
        if (n < 0 && errno == EINTR) continue;
        // Check EOF with read too: virtual files may report zero length.
        if (n == 0 || (n < 0 && (errno == EXDEV || errno == EINVAL || errno == EOPNOTSUPP ||
                                errno == ENOSYS || errno == EBADF || errno == EPERM))) break;
        if (n < 0) return detail::failure({Errc::io, errno}, pos.bytes);
        pos.bytes += n;
        pos.accelerated = true;
    }
#else
    (void)fast;
#endif
    std::array<std::byte, 65536> block;
    for (;;) {
        auto n = src.read(block, ctl);
        if (!n) return detail::failure(n.error(), pos.bytes);
        if (!*n) return pos;
        pos.peak_buffered = std::max(pos.peak_buffered, *n);
        auto written = detail::drain(dst, ByteView(block).first(*n), ctl, pos);
        if (!written) return written;
        pos = *written;
    }
}

namespace detail {
inline Result<Output> open_stage(Path& temp, const Path& dest) {
    static std::atomic<unsigned long long> serial{0};
#ifdef _WIN32
    const auto pid = _getpid();
#else
    const auto pid = getpid();
#endif
    // Keep the temporary component short and different from the final name,
    // even if the target is already at the filesystem's component length limit.
    auto prefix = dest.filename().native().starts_with('.') ? "_cx-" : ".cx-";
    for (unsigned attempt = 0; attempt < 32; ++attempt) {
        temp = dest.parent_path() / (prefix + std::to_string(pid) + "-" +
            std::to_string(serial.fetch_add(1, std::memory_order_relaxed)));
        auto out = Output::open(temp);
        if (out || out.error().native != EEXIST) return out;
    }
    return std::unexpected(Error{Errc::io, EEXIST});
}

template<class Produce>
Written save(const Path& dest, const WriteOptions& opts, Produce produce) {
    if (!valid_path(dest)) return failure({Errc::invalid_path});
    if (auto ok = opts.control.check(); !ok) return failure(ok.error());
    const bool staged = opts.mode == Mode::replace;
    Path temp;
    struct Cleanup {
        const Path& path;
        bool active = false;
        ~Cleanup() { if (active) { std::error_code ec; std::filesystem::remove(path, ec); } }
    } cleanup{temp};
    auto out = staged ? open_stage(temp, dest) : Output::open(dest, opts.mode == Mode::append);
    if (!out) return failure(out.error());
    cleanup.active = staged;
    auto w = produce(*out);
    auto closed = std::move(*out).finish();
    if (!w) { w.error().committed = !staged; return w; }
    if (!closed) return failure(closed.error(), w->bytes, !staged);
    if (staged) {
        if (auto ok = opts.control.check(); !ok) return failure(ok.error(), w->bytes);
#ifdef _WIN32
        if (!MoveFileExW(temp.c_str(), dest.c_str(), MOVEFILE_REPLACE_EXISTING))
            return failure({Errc::io, static_cast<int>(GetLastError())}, w->bytes);
#else
        if (::rename(temp.c_str(), dest.c_str())) return failure({Errc::io, errno}, w->bytes);
#endif
        cleanup.active = false;
    }
    return w;
}
} // namespace detail
[[nodiscard]] inline Written write(const Path& dest, ByteView bytes, WriteOptions opts = {}) {
    return detail::save(dest, opts, [&](Output& out) { return detail::drain(out, bytes, opts.control); });
}
[[nodiscard]] inline Written write(const Path& dest, std::string_view text, WriteOptions opts = {}) {
    if (auto ok = opts.control.check(); !ok) return detail::failure(ok.error());
    if (!valid_utf8(text)) return detail::failure({Errc::invalid_utf8});
    return write(dest, std::as_bytes(std::span(text)), opts);
}
[[nodiscard]] inline Written write(const Path& dest, Input&& source, WriteOptions opts = {}) {
    Input in(std::move(source));
    if (auto ok = opts.control.check(); !ok) return detail::failure(ok.error());
    if (!detail::valid_path(dest)) return detail::failure({Errc::invalid_path});
    auto same = detail::identical(in.handle_.fd, dest);
    if (!same) return detail::failure(same.error());
    if (*same) return detail::failure({Errc::same_file});
    return detail::save(dest, opts, [&](Output& out) { return transfer(in, out, opts.control, opts.fast); });
}
[[nodiscard]] inline Written write(const Path& dest, const File& source, WriteOptions opts = {}) {
    if (auto ok = opts.control.check(); !ok) return detail::failure(ok.error());
    if (!detail::valid_path(dest) || !detail::valid_path(source.path()))
        return detail::failure({Errc::invalid_path});
    auto in = source.open();
    if (!in) return detail::failure(in.error());
    return write(dest, std::move(*in), opts);
}
} // namespace cx::core
namespace cx { using core::file; using core::write; }
