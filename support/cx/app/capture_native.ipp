// SPDX-License-Identifier: Apache-2.0
#ifndef CX_APP_CAPTURE_NATIVE_HEADERS_INCLUDED
#define CX_APP_CAPTURE_NATIVE_HEADERS_INCLUDED
#include <cx/app/capture.hpp>
#include "process_environment_native.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <chrono>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/wait.h>
#include <signal.h>
#include <unistd.h>
extern char **environ;
#endif
#endif

#if defined(__has_cpp_attribute) && __has_cpp_attribute(cx::unsafe)
#define CX_APP_CAPTURE_UNSAFE [[cx::unsafe("ffi")]]
#else
#define CX_APP_CAPTURE_UNSAFE
#endif

namespace cx::app::detail {

inline constexpr std::size_t kCapturePostExitDrainCap = std::size_t{16} * 1024 * 1024;
inline constexpr std::size_t kCaptureScratchSize = 16384;

inline void append_capped(Buffer &buf, std::span<const std::byte> chunk, std::size_t cap,
                          bool &truncated) {
    if (chunk.empty())
        return;
    const std::size_t current = buf.size();
    if (current >= cap) {
        truncated = true;
        return;
    }
    const std::size_t remaining = cap - current;
    const std::size_t to_copy = chunk.size() < remaining ? chunk.size() : remaining;
    if (chunk.size() > remaining)
        truncated = true;
    if (to_copy == 0)
        return;
    const std::size_t needed = current + to_copy;
    if (buf.capacity() < needed) {
        const std::size_t doubled =
            buf.capacity() == 0
                ? std::size_t{4096}
                : (buf.capacity() > cap / 2 ? cap : buf.capacity() * 2);
        const std::size_t next_cap = std::min(cap, std::max(doubled, needed));
        buf.reserve(next_cap);
    }
    buf.resize(needed);
    std::memcpy(buf.bytes().data() + current, chunk.data(), to_copy);
}

#ifdef _WIN32

class WinHandleGuard {
    HANDLE handle_ = INVALID_HANDLE_VALUE;

  public:
    WinHandleGuard() noexcept = default;
    explicit WinHandleGuard(HANDLE h) noexcept
        : handle_(h == nullptr ? INVALID_HANDLE_VALUE : h) {}
    WinHandleGuard(const WinHandleGuard &) = delete;
    WinHandleGuard &operator=(const WinHandleGuard &) = delete;
    WinHandleGuard(WinHandleGuard &&other) noexcept : handle_(other.release()) {}
    WinHandleGuard &operator=(WinHandleGuard &&other) noexcept {
        if (this != &other) {
            close();
            handle_ = other.release();
        }
        return *this;
    }
    ~WinHandleGuard() { close(); }

    [[nodiscard]] bool valid() const noexcept {
        return handle_ != nullptr && handle_ != INVALID_HANDLE_VALUE;
    }
    [[nodiscard]] HANDLE get() const noexcept { return handle_; }
    HANDLE release() noexcept {
        HANDLE h = handle_;
        handle_ = INVALID_HANDLE_VALUE;
        return h;
    }
    void close() noexcept {
        if (valid()) {
            CX_APP_CAPTURE_UNSAFE {
                // SAFETY: handle_ is a live OS handle owned exclusively by this guard.
                ::CloseHandle(handle_);
            }
            handle_ = INVALID_HANDLE_VALUE;
        }
    }
};

struct WinCaptureStream {
    WinHandleGuard read_handle;
    Buffer *buffer;
    std::size_t cap;
    bool *truncated;
    bool open = true;
};

inline void append_quoted_wide(std::wstring &out, const std::wstring &arg) {
    out.push_back(L'"');
    std::size_t slashes = 0;
    for (wchar_t c : arg) {
        if (c == L'\\') {
            ++slashes;
            continue;
        }
        if (c == L'"')
            out.append(slashes * 2 + 1, L'\\');
        else
            out.append(slashes, L'\\');
        slashes = 0;
        out.push_back(c);
    }
    out.append(slashes * 2, L'\\');
    out.push_back(L'"');
}

[[nodiscard]] inline std::error_code make_win_pipe_pair(WinHandleGuard &read_end,
                                                        WinHandleGuard &write_end) {
    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.lpSecurityDescriptor = nullptr;
    sa.bInheritHandle = TRUE;

    HANDLE raw_read = INVALID_HANDLE_VALUE;
    HANDLE raw_write = INVALID_HANDLE_VALUE;
    BOOL ok = FALSE;
    DWORD err = ERROR_SUCCESS;
    CX_APP_CAPTURE_UNSAFE {
        // SAFETY: raw_read, raw_write, and sa point to valid stack objects.
        ok = ::CreatePipe(&raw_read, &raw_write, &sa, 0);
        if (!ok)
            err = ::GetLastError();
    }
    if (!ok)
        return std::error_code(static_cast<int>(err), std::system_category());

    WinHandleGuard rg(raw_read);
    WinHandleGuard wg(raw_write);

    BOOL info_ok = FALSE;
    CX_APP_CAPTURE_UNSAFE {
        // SAFETY: rg.get() is a valid pipe handle created above.
        info_ok = ::SetHandleInformation(rg.get(), HANDLE_FLAG_INHERIT, 0);
        if (!info_ok)
            err = ::GetLastError();
    }
    if (!info_ok)
        return std::error_code(static_cast<int>(err), std::system_category());

    read_end = std::move(rg);
    write_end = std::move(wg);
    return {};
}

[[nodiscard]] inline std::error_code
drain_win_pipe(WinCaptureStream &stream, std::array<std::byte, kCaptureScratchSize> &scratch,
               bool &did_work, std::size_t *budget = nullptr) {
    DWORD avail = 0;
    BOOL peeked = FALSE;
    DWORD err = ERROR_SUCCESS;
    CX_APP_CAPTURE_UNSAFE {
        // SAFETY: read_handle is an open pipe read handle and avail is writable storage.
        peeked = ::PeekNamedPipe(stream.read_handle.get(), nullptr, 0, nullptr, &avail, nullptr);
        if (!peeked)
            err = ::GetLastError();
    }
    if (!peeked) {
        if (err == ERROR_BROKEN_PIPE || err == ERROR_PIPE_NOT_CONNECTED) {
            stream.open = false;
            stream.read_handle.close();
            return {};
        }
        return std::error_code(static_cast<int>(err), std::system_category());
    }
    if (avail == 0)
        return {};

    std::size_t to_read = static_cast<std::size_t>(avail);
    if (to_read > scratch.size())
        to_read = scratch.size();
    if (budget && to_read > *budget)
        to_read = *budget;
    if (to_read == 0)
        return {};

    DWORD bytes_read = 0;
    BOOL read_ok = FALSE;
    CX_APP_CAPTURE_UNSAFE {
        // SAFETY: read_handle is open, scratch has size >= to_read, and bytes_read is writable.
        read_ok = ::ReadFile(stream.read_handle.get(), scratch.data(),
                             static_cast<DWORD>(to_read), &bytes_read, nullptr);
        if (!read_ok)
            err = ::GetLastError();
    }
    if (!read_ok) {
        if (err == ERROR_BROKEN_PIPE || err == ERROR_PIPE_NOT_CONNECTED) {
            stream.open = false;
            stream.read_handle.close();
            return {};
        }
        return std::error_code(static_cast<int>(err), std::system_category());
    }
    if (bytes_read == 0) {
        stream.open = false;
        stream.read_handle.close();
        return {};
    }

    did_work = true;
    const std::size_t count = static_cast<std::size_t>(bytes_read);
    if (budget)
        *budget -= count;
    append_capped(*stream.buffer, std::span<const std::byte>(scratch.data(), count), stream.cap,
                  *stream.truncated);
    return {};
}

[[nodiscard]] Result<CapturedProcess, CaptureError>
process_run_capture_native(const ProcessCommand &cmd, CaptureOptions options) {
    NativeProcessEnvironment environment;
    if (const auto error = environment.prepare(cmd.environment))
        return std::unexpected(CaptureError(CaptureStage::validate, error));
    WinHandleGuard stdout_read;
    WinHandleGuard stdout_write;
    if (auto err = make_win_pipe_pair(stdout_read, stdout_write))
        return std::unexpected(CaptureError(CaptureStage::pipe, err));

    WinHandleGuard stderr_read;
    WinHandleGuard stderr_write;
    if (auto err = make_win_pipe_pair(stderr_read, stderr_write))
        return std::unexpected(CaptureError(CaptureStage::pipe, err));

    const std::wstring exe = cx::detail::utf8_to_utf16_unchecked(cmd.executable.utf8());
    std::wstring line;
    append_quoted_wide(line, exe);
    for (const auto &arg : cmd.argv) {
        line.push_back(L' ');
        append_quoted_wide(line, cx::detail::utf8_to_utf16_unchecked(arg.utf8()));
    }
    std::wstring cwd;
    if (cmd.cwd)
        cwd = cmd.cwd->native().native();

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    CX_APP_CAPTURE_UNSAFE {
        // SAFETY: GetStdHandle retrieves the process standard input handle with no ownership transfer.
        si.hStdInput = ::GetStdHandle(STD_INPUT_HANDLE);
    }
    si.hStdOutput = stdout_write.get();
    si.hStdError = stderr_write.get();

    // Use explicit lpApplicationName for path-qualified executables; allow PATH
    // resolution via lpCommandLine for bare command names without embedded quotes.
    const bool use_app_name = exe.find_first_of(L"\\/:\"") != std::wstring::npos;
    const wchar_t *app_name = use_app_name ? exe.c_str() : nullptr;

    PROCESS_INFORMATION pi{};
    BOOL created = FALSE;
    DWORD spawn_err = ERROR_SUCCESS;
    CX_APP_CAPTURE_UNSAFE {
        // SAFETY: strings are NUL-free and live across the call; line.data() is writable;
        // write pipe handles are inheritable while read pipe handles are non-inheritable.
        created = ::CreateProcessW(app_name, line.data(), nullptr, nullptr, TRUE, environment.flags(), environment.data(),
                                   cmd.cwd ? cwd.c_str() : nullptr, &si, &pi);
        if (!created)
            spawn_err = ::GetLastError();
    }

    // Close parent's copies of write ends immediately so EOF is observed on child exit.
    stdout_write.close();
    stderr_write.close();

    if (!created) {
        return std::unexpected(CaptureError(
            CaptureStage::spawn, std::error_code(static_cast<int>(spawn_err), std::system_category())));
    }

    WinHandleGuard thread_guard(pi.hThread);
    WinHandleGuard proc_guard(pi.hProcess);
    thread_guard.close();

    CapturedProcess result{ProcessStatus{ProcessTermination::exited, 0}, {}, {}, false, false};
    std::array<WinCaptureStream, 2> streams{{
        {std::move(stdout_read), &result.stdout_bytes, options.max_stdout_bytes,
         &result.stdout_truncated, true},
        {std::move(stderr_read), &result.stderr_bytes, options.max_stderr_bytes,
         &result.stderr_truncated, true},
    }};
    std::array<std::byte, kCaptureScratchSize> scratch{};

    bool process_exited = false;
    bool cancelled = false;
    while (streams[0].open || streams[1].open) {
        const bool deadline_reached = options.deadline &&
            std::chrono::steady_clock::now() >= *options.deadline;
        if (!cancelled && (options.stop_token.stop_requested() || deadline_reached)) {
            cancelled = true;
            CX_APP_CAPTURE_UNSAFE {
                // SAFETY: proc_guard owns the child process created above.
                (void)::TerminateProcess(proc_guard.get(), 1);
            }
        }
        bool did_work = false;
        for (auto &stream : streams) {
            if (!stream.open)
                continue;
            if (auto derr = drain_win_pipe(stream, scratch, did_work)) {
                for (auto &s : streams)
                    s.read_handle.close();
                CX_APP_CAPTURE_UNSAFE {
                    // SAFETY: proc_guard owns a valid process handle from CreateProcessW.
                    ::WaitForSingleObject(proc_guard.get(), INFINITE);
                }
                return std::unexpected(CaptureError(CaptureStage::capture, derr));
            }
        }
        if (!streams[0].open && !streams[1].open)
            break;

        DWORD wait_rc = WAIT_FAILED;
        DWORD wait_err = ERROR_SUCCESS;
        const DWORD timeout_ms = did_work ? 0u : 10u;
        CX_APP_CAPTURE_UNSAFE {
            // SAFETY: proc_guard owns a valid process handle from CreateProcessW.
            wait_rc = ::WaitForSingleObject(proc_guard.get(), timeout_ms);
            if (wait_rc == WAIT_FAILED)
                wait_err = ::GetLastError();
        }
        if (wait_rc == WAIT_FAILED) {
            return std::unexpected(CaptureError(
                CaptureStage::wait, std::error_code(static_cast<int>(wait_err), std::system_category())));
        }
        if (wait_rc == WAIT_OBJECT_0) {
            process_exited = true;
            // Child-exit drain policy: direct child has exited; drain buffered pipe data
            // up to a bounded post-exit limit, then close without hanging on descendants.
            std::size_t budget = kCapturePostExitDrainCap;
            while ((streams[0].open || streams[1].open) && budget > 0) {
                bool post_work = false;
                for (auto &stream : streams) {
                    if (!stream.open)
                        continue;
                    if (auto derr = drain_win_pipe(stream, scratch, post_work, &budget))
                        return std::unexpected(CaptureError(CaptureStage::capture, derr));
                }
                if (!post_work)
                    break;
            }
            for (auto &s : streams) {
                s.read_handle.close();
                s.open = false;
            }
            break;
        }
    }

    if (!process_exited) {
        DWORD wait_rc = WAIT_FAILED;
        DWORD wait_err = ERROR_SUCCESS;
        CX_APP_CAPTURE_UNSAFE {
            // SAFETY: proc_guard owns a valid process handle from CreateProcessW.
            wait_rc = ::WaitForSingleObject(proc_guard.get(), INFINITE);
            if (wait_rc != WAIT_OBJECT_0)
                wait_err = ::GetLastError();
        }
        if (wait_rc != WAIT_OBJECT_0) {
            return std::unexpected(CaptureError(
                CaptureStage::wait, std::error_code(static_cast<int>(wait_err), std::system_category())));
        }
    }

    DWORD code = 0;
    BOOL got_code = FALSE;
    DWORD code_err = ERROR_SUCCESS;
    CX_APP_CAPTURE_UNSAFE {
        // SAFETY: proc_guard remains open and code points to writable storage.
        got_code = ::GetExitCodeProcess(proc_guard.get(), &code);
        if (!got_code)
            code_err = ::GetLastError();
    }
    if (!got_code) {
        return std::unexpected(CaptureError(
            CaptureStage::reap, std::error_code(static_cast<int>(code_err), std::system_category())));
    }
    result.status = ProcessStatus{ProcessTermination::exited, static_cast<int>(code)};
    result.cancelled = cancelled;
    return result;
}

#else

class PosixFdGuard {
    int fd_ = -1;

  public:
    PosixFdGuard() noexcept = default;
    explicit PosixFdGuard(int fd) noexcept : fd_(fd) {}
    PosixFdGuard(const PosixFdGuard &) = delete;
    PosixFdGuard &operator=(const PosixFdGuard &) = delete;
    PosixFdGuard(PosixFdGuard &&other) noexcept : fd_(other.release()) {}
    PosixFdGuard &operator=(PosixFdGuard &&other) noexcept {
        if (this != &other) {
            close();
            fd_ = other.release();
        }
        return *this;
    }
    ~PosixFdGuard() { close(); }

    [[nodiscard]] bool valid() const noexcept { return fd_ >= 0; }
    [[nodiscard]] int get() const noexcept { return fd_; }
    int release() noexcept {
        const int fd = fd_;
        fd_ = -1;
        return fd;
    }
    void close() noexcept {
        if (fd_ >= 0) {
            CX_APP_CAPTURE_UNSAFE {
                // SAFETY: fd_ is an open file descriptor owned exclusively by this guard.
                ::close(fd_);
            }
            fd_ = -1;
        }
    }
};

class SpawnFileActionsGuard {
    posix_spawn_file_actions_t actions_{};
    bool active_ = false;

  public:
    SpawnFileActionsGuard() noexcept = default;
    SpawnFileActionsGuard(const SpawnFileActionsGuard &) = delete;
    SpawnFileActionsGuard &operator=(const SpawnFileActionsGuard &) = delete;
    ~SpawnFileActionsGuard() { destroy(); }

    [[nodiscard]] int init() noexcept {
        int rc = 0;
        CX_APP_CAPTURE_UNSAFE {
            // SAFETY: actions_ is uninitialized storage on this object.
            rc = ::posix_spawn_file_actions_init(&actions_);
        }
        active_ = (rc == 0);
        return rc;
    }
    [[nodiscard]] posix_spawn_file_actions_t *get() noexcept { return &actions_; }
    void destroy() noexcept {
        if (active_) {
            CX_APP_CAPTURE_UNSAFE {
                // SAFETY: actions_ was initialized via posix_spawn_file_actions_init.
                ::posix_spawn_file_actions_destroy(&actions_);
            }
            active_ = false;
        }
    }
};

struct PosixCaptureStream {
    PosixFdGuard read_fd;
    Buffer *buffer;
    std::size_t cap;
    bool *truncated;
    bool open = true;
};

[[nodiscard]] inline std::error_code normalize_pipe_fd(PosixFdGuard &guard) {
    // Keep pipe fds above STDIN/STDOUT/STDERR so dup2 onto 1 and 2 cannot clobber them.
    if (guard.get() < 3) {
        int moved = -1;
        CX_APP_CAPTURE_UNSAFE {
#ifdef F_DUPFD_CLOEXEC
            // SAFETY: guard.get() is a valid open descriptor.
            moved = ::fcntl(guard.get(), F_DUPFD_CLOEXEC, 3);
#else
            moved = ::fcntl(guard.get(), F_DUPFD, 3);
#endif
        }
        if (moved < 0)
            return std::error_code(errno, std::generic_category());
        guard = PosixFdGuard(moved);
    }
    int flags = 0;
    CX_APP_CAPTURE_UNSAFE {
        // SAFETY: guard.get() is a valid open descriptor.
        flags = ::fcntl(guard.get(), F_GETFD);
    }
    if (flags < 0)
        return std::error_code(errno, std::generic_category());
    if ((flags & FD_CLOEXEC) == 0) {
        int rc = 0;
        CX_APP_CAPTURE_UNSAFE {
            // SAFETY: guard.get() is a valid open descriptor.
            rc = ::fcntl(guard.get(), F_SETFD, flags | FD_CLOEXEC);
        }
        if (rc < 0)
            return std::error_code(errno, std::generic_category());
    }
    return {};
}

[[nodiscard]] inline std::error_code make_posix_pipe_pair(PosixFdGuard &read_end,
                                                          PosixFdGuard &write_end) {
    int fds[2]{-1, -1};
    CX_APP_CAPTURE_UNSAFE {
        // SAFETY: fds points to a two-element int array.
        if (::pipe(fds) != 0)
            return std::error_code(errno, std::generic_category());
    }
    PosixFdGuard rg(fds[0]);
    PosixFdGuard wg(fds[1]);
    if (auto err = normalize_pipe_fd(rg))
        return err;
    if (auto err = normalize_pipe_fd(wg))
        return err;
    read_end = std::move(rg);
    write_end = std::move(wg);
    return {};
}

[[nodiscard]] inline std::error_code set_nonblocking_fd(int fd) {
    int flags = 0;
    CX_APP_CAPTURE_UNSAFE {
        // SAFETY: fd is an open pipe read descriptor.
        flags = ::fcntl(fd, F_GETFL);
    }
    if (flags < 0)
        return std::error_code(errno, std::generic_category());
    if ((flags & O_NONBLOCK) == 0) {
        int rc = 0;
        CX_APP_CAPTURE_UNSAFE {
            // SAFETY: fd is an open pipe read descriptor.
            rc = ::fcntl(fd, F_SETFL, flags | O_NONBLOCK);
        }
        if (rc < 0)
            return std::error_code(errno, std::generic_category());
    }
    return {};
}

inline void reap_child_best_effort(pid_t pid) noexcept {
    int status = 0;
    pid_t waited = -1;
    do {
        CX_APP_CAPTURE_UNSAFE {
            // SAFETY: pid is a spawned child not yet reaped; status is valid storage.
            waited = ::waitpid(pid, &status, 0);
        }
    } while (waited < 0 && errno == EINTR);
}

[[nodiscard]] inline std::error_code
drain_posix_pipe(PosixCaptureStream &stream, std::array<std::byte, kCaptureScratchSize> &scratch,
                 std::size_t *budget = nullptr) {
    for (;;) {
        if (budget && *budget == 0)
            return {};
        std::size_t to_read = scratch.size();
        if (budget && to_read > *budget)
            to_read = *budget;
        ssize_t n = 0;
        CX_APP_CAPTURE_UNSAFE {
            // SAFETY: read_fd is an open non-blocking pipe fd; scratch has size >= to_read.
            n = ::read(stream.read_fd.get(), scratch.data(), to_read);
        }
        if (n > 0) {
            const std::size_t count = static_cast<std::size_t>(n);
            if (budget)
                *budget -= count;
            append_capped(*stream.buffer, std::span<const std::byte>(scratch.data(), count),
                          stream.cap, *stream.truncated);
            continue;
        }
        if (n == 0) {
            stream.open = false;
            stream.read_fd.close();
            return {};
        }
        const int err = errno;
        if (err == EINTR)
            continue;
        if (err == EAGAIN || err == EWOULDBLOCK)
            return {};
        return std::error_code(err, std::generic_category());
    }
}

[[nodiscard]] Result<CapturedProcess, CaptureError>
process_run_capture_native(const ProcessCommand &cmd, CaptureOptions options) {
    NativeProcessEnvironment environment;
    if (const auto error = environment.prepare(cmd.environment))
        return std::unexpected(CaptureError(CaptureStage::validate, error));
    PosixFdGuard stdout_read;
    PosixFdGuard stdout_write;
    if (auto err = make_posix_pipe_pair(stdout_read, stdout_write))
        return std::unexpected(CaptureError(CaptureStage::pipe, err));

    PosixFdGuard stderr_read;
    PosixFdGuard stderr_write;
    if (auto err = make_posix_pipe_pair(stderr_read, stderr_write))
        return std::unexpected(CaptureError(CaptureStage::pipe, err));

    std::vector<std::string> storage;
    storage.reserve(cmd.argv.size() + 1);
    storage.emplace_back(cmd.executable.utf8());
    for (const auto &a : cmd.argv)
        storage.emplace_back(a.utf8());
    std::vector<char *> argv;
    argv.reserve(storage.size() + 1);
    for (auto &s : storage)
        argv.push_back(s.data());
    argv.push_back(nullptr);

    SpawnFileActionsGuard actions;
    int rc = actions.init();
    if (rc != 0) {
        return std::unexpected(
            CaptureError(CaptureStage::spawn, std::error_code(rc, std::generic_category())));
    }

    CX_APP_CAPTURE_UNSAFE {
        // SAFETY: actions is initialized and all pipe fds are valid and >= 3.
        if (rc == 0)
            rc = ::posix_spawn_file_actions_adddup2(actions.get(), stdout_write.get(), STDOUT_FILENO);
        if (rc == 0)
            rc = ::posix_spawn_file_actions_adddup2(actions.get(), stderr_write.get(), STDERR_FILENO);
        if (rc == 0)
            rc = ::posix_spawn_file_actions_addclose(actions.get(), stdout_read.get());
        if (rc == 0)
            rc = ::posix_spawn_file_actions_addclose(actions.get(), stdout_write.get());
        if (rc == 0)
            rc = ::posix_spawn_file_actions_addclose(actions.get(), stderr_read.get());
        if (rc == 0)
            rc = ::posix_spawn_file_actions_addclose(actions.get(), stderr_write.get());
        if (rc == 0 && cmd.cwd) {
#if defined(__linux__)
            rc = ::posix_spawn_file_actions_addchdir_np(actions.get(), cmd.cwd->native().c_str());
#else
            rc = ENOTSUP;
#endif
        }
    }

    pid_t pid = -1;
    if (rc == 0) {
        CX_APP_CAPTURE_UNSAFE {
            // SAFETY: storage and argv remain live and NUL-terminated for posix_spawnp.
            rc = ::posix_spawnp(&pid, storage[0].c_str(), actions.get(), nullptr, argv.data(),
                                environment.data());
        }
    }
    actions.destroy();

    // Close parent's write ends immediately so EOF is delivered when child closes them.
    stdout_write.close();
    stderr_write.close();

    if (rc != 0) {
        return std::unexpected(
            CaptureError(CaptureStage::spawn, std::error_code(rc, std::generic_category())));
    }

    if (auto err = set_nonblocking_fd(stdout_read.get())) {
        stdout_read.close();
        stderr_read.close();
        reap_child_best_effort(pid);
        return std::unexpected(CaptureError(CaptureStage::capture, err));
    }
    if (auto err = set_nonblocking_fd(stderr_read.get())) {
        stdout_read.close();
        stderr_read.close();
        reap_child_best_effort(pid);
        return std::unexpected(CaptureError(CaptureStage::capture, err));
    }

    CapturedProcess result{ProcessStatus{ProcessTermination::exited, 0}, {}, {}, false, false};
    std::array<PosixCaptureStream, 2> streams{{
        {std::move(stdout_read), &result.stdout_bytes, options.max_stdout_bytes,
         &result.stdout_truncated, true},
        {std::move(stderr_read), &result.stderr_bytes, options.max_stderr_bytes,
         &result.stderr_truncated, true},
    }};
    std::array<std::byte, kCaptureScratchSize> scratch{};

    bool child_reaped = false;
    bool cancelled = false;
    int child_status = 0;

    while (streams[0].open || streams[1].open) {
        const bool deadline_reached = options.deadline &&
            std::chrono::steady_clock::now() >= *options.deadline;
        if (!cancelled && (options.stop_token.stop_requested() || deadline_reached)) {
            cancelled = true;
            int kill_rc = 0;
            CX_APP_CAPTURE_UNSAFE {
                // SAFETY: pid is the child process spawned above; SIGKILL requests its termination.
                kill_rc = ::kill(pid, SIGKILL);
            }
            if (kill_rc != 0 && errno != ESRCH) {
                for (auto &s : streams)
                    s.read_fd.close();
                reap_child_best_effort(pid);
                return std::unexpected(CaptureError(
                    CaptureStage::wait, std::error_code(errno, std::generic_category())));
            }
        }
        struct pollfd pfds[2]{};
        nfds_t nfds = 0;
        std::size_t map_idx[2]{0, 0};
        for (std::size_t i = 0; i < streams.size(); ++i) {
            if (!streams[i].open)
                continue;
            map_idx[nfds] = i;
            pfds[nfds++] = pollfd{streams[i].read_fd.get(), POLLIN, 0};
        }

        int poll_rc = 0;
        CX_APP_CAPTURE_UNSAFE {
            // SAFETY: pfds contains nfds valid open descriptors for the poll call.
            poll_rc = ::poll(pfds, nfds, 50);
        }
        if (poll_rc < 0) {
            const int err = errno;
            if (err == EINTR)
                continue;
            for (auto &s : streams)
                s.read_fd.close();
            reap_child_best_effort(pid);
            return std::unexpected(
                CaptureError(CaptureStage::capture, std::error_code(err, std::generic_category())));
        }

        if (poll_rc > 0) {
            for (nfds_t i = 0; i < nfds; ++i) {
                const short ev = pfds[i].revents;
                if (ev == 0)
                    continue;
                if (ev & POLLNVAL) {
                    for (auto &s : streams)
                        s.read_fd.close();
                    reap_child_best_effort(pid);
                    return std::unexpected(
                        CaptureError(CaptureStage::capture, {EBADF, std::generic_category()}));
                }
                if (ev & (POLLIN | POLLHUP | POLLERR)) {
                    if (auto derr = drain_posix_pipe(streams[map_idx[i]], scratch)) {
                        for (auto &s : streams)
                            s.read_fd.close();
                        reap_child_best_effort(pid);
                        return std::unexpected(CaptureError(CaptureStage::capture, derr));
                    }
                }
            }
        }
        if (!streams[0].open && !streams[1].open)
            break;

        pid_t waited = -1;
        do {
            CX_APP_CAPTURE_UNSAFE {
                // SAFETY: pid is the child spawned above and child_status is writable storage.
                waited = ::waitpid(pid, &child_status, WNOHANG);
            }
        } while (waited < 0 && errno == EINTR);
        if (waited < 0) {
            return std::unexpected(CaptureError(
                CaptureStage::wait, std::error_code(errno, std::generic_category())));
        }
        if (waited == pid) {
            child_reaped = true;
            // Child-exit drain policy: direct child has exited; perform one bounded
            // non-blocking drain pass for buffered bytes, then close without hanging
            // on any descendant process that inherited a pipe write end.
            std::size_t budget = kCapturePostExitDrainCap;
            for (auto &stream : streams) {
                if (!stream.open)
                    continue;
                if (auto derr = drain_posix_pipe(stream, scratch, &budget))
                    return std::unexpected(CaptureError(CaptureStage::capture, derr));
                stream.read_fd.close();
                stream.open = false;
            }
            break;
        }
    }

    if (!child_reaped) {
        pid_t waited = -1;
        do {
            CX_APP_CAPTURE_UNSAFE {
                // SAFETY: pid is the child spawned above and child_status is writable storage.
                waited = ::waitpid(pid, &child_status, 0);
            }
        } while (waited < 0 && errno == EINTR);
        if (waited < 0) {
            return std::unexpected(CaptureError(
                CaptureStage::wait, std::error_code(errno, std::generic_category())));
        }
    }

    result.cancelled = cancelled;
    if (WIFEXITED(child_status)) {
        result.status = ProcessStatus{ProcessTermination::exited, WEXITSTATUS(child_status)};
        return result;
    }
    if (WIFSIGNALED(child_status)) {
        result.status = ProcessStatus{ProcessTermination::signaled, WTERMSIG(child_status)};
        return result;
    }
    return std::unexpected(
        CaptureError(CaptureStage::reap, std::error_code(ECHILD, std::generic_category())));
}

#endif

} // namespace cx::app::detail
#undef CX_APP_CAPTURE_UNSAFE
