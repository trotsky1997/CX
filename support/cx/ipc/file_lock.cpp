// SPDX-License-Identifier: Apache-2.0
#include "file_lock.hpp"
#include <cerrno>
#include <thread>
#include <utility>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#if defined(__linux__)
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif
#endif

namespace cx::ipc {
struct FileLock::Impl {
#ifdef _WIN32
    HANDLE handle = INVALID_HANDLE_VALUE;
#else
    int fd = -1;
#endif
    bool locked = false;
    FileLockMode mode = FileLockMode::exclusive;
};
namespace {
Error error(ErrorCode code, const char* op, const char* message, int native = 0) {
    return Error{code, op, message, native};
}
}
FileLock::FileLock() noexcept = default;
FileLock::FileLock(std::unique_ptr<Impl> p) noexcept : impl_(std::move(p)) {}
FileLock::~FileLock() { close(); }
FileLock::FileLock(FileLock&&) noexcept = default;
FileLock& FileLock::operator=(FileLock&& other) noexcept {
    if (this != &other) { close(); impl_ = std::move(other.impl_); }
    return *this;
}
bool FileLock::owns_lock() const noexcept { return impl_ && impl_->locked; }
void FileLock::close() noexcept {
    if (!impl_) return;
#ifdef _WIN32
    if (impl_->handle != INVALID_HANDLE_VALUE) {
        if (impl_->locked) { OVERLAPPED ov{}; UnlockFileEx(impl_->handle, 0, MAXDWORD, MAXDWORD, &ov); }
        CloseHandle(impl_->handle);
        impl_->handle = INVALID_HANDLE_VALUE;
    }
#elif defined(__linux__)
    if (impl_->fd >= 0) { if (impl_->locked) (void)::flock(impl_->fd, LOCK_UN); (void)::close(impl_->fd); impl_->fd = -1; }
#endif
    impl_->locked = false;
    impl_.reset();
}
Result<bool> FileLock::acquire(FileLock& destination, const std::filesystem::path& path,
                               FileLockMode mode, std::chrono::milliseconds timeout,
                               std::stop_token stop) {
    if (timeout.count() < 0 || path.empty())
        return std::unexpected(error(ErrorCode::invalid_endpoint, "FileLock::acquire", "Invalid lock path or timeout"));
    if (destination.owns_lock())
        return std::unexpected(error(ErrorCode::already_exists, "FileLock::acquire", "Destination already owns a lock"));
    if (mode != FileLockMode::shared && mode != FileLockMode::exclusive)
        return std::unexpected(error(ErrorCode::unsupported, "FileLock::acquire", "Unsupported lock mode"));
    auto p = std::make_unique<Impl>();
#ifdef _WIN32
    const auto& native = path.native();
    if ((native.size() >= 2 && (native[0] == L'\\' || native[0] == L'/') &&
         (native[1] == L'\\' || native[1] == L'/')) ||
        (native.size() >= 4 && native[0] == L'\\' && native[1] == L'?' && native[2] == L'?' && native[3] == L'\\'))
        return std::unexpected(error(ErrorCode::unsupported, "FileLock::acquire", "Remote or device paths are unsupported"));
    p->handle = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE,
                            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                            nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (p->handle == INVALID_HANDLE_VALUE) {
        const DWORD e = GetLastError();
        return std::unexpected(error(e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND ? ErrorCode::not_found : ErrorCode::system,
                                     "FileLock::open", "Could not open lockfile", static_cast<int>(e)));
    }
#elif defined(__linux__)
    p->fd = ::open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0666);
    if (p->fd < 0)
        return std::unexpected(error(errno == ENOENT ? ErrorCode::not_found : ErrorCode::system,
                                     "FileLock::open", "Could not open lockfile", errno));
#else
    return std::unexpected(error(ErrorCode::unsupported, "FileLock::acquire", "File locks are unsupported on this platform"));
#endif
    p->mode = mode;
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    for (;;) {
        if (stop.stop_requested()) {
#ifdef _WIN32
            CloseHandle(p->handle);
#else
            ::close(p->fd);
#endif
            return std::unexpected(error(ErrorCode::interrupted, "FileLock::acquire", "Lock acquisition interrupted"));
        }
#ifdef _WIN32
        OVERLAPPED ov{};
        DWORD flags = LOCKFILE_FAIL_IMMEDIATELY;
        if (mode == FileLockMode::exclusive) flags |= LOCKFILE_EXCLUSIVE_LOCK;
        const BOOL ok = LockFileEx(p->handle, flags, 0, MAXDWORD, MAXDWORD, &ov);
        const DWORD native = ok ? ERROR_SUCCESS : GetLastError();
        if (ok) p->locked = true;
        else if (native != ERROR_LOCK_VIOLATION && native != ERROR_IO_PENDING) {
            CloseHandle(p->handle);
            return std::unexpected(error(ErrorCode::system, "FileLock::lock", "Lock operation failed", static_cast<int>(native)));
        }
#else
        const int op = (mode == FileLockMode::exclusive ? LOCK_EX : LOCK_SH) | LOCK_NB;
        if (::flock(p->fd, op) == 0) p->locked = true;
        else if (errno != EWOULDBLOCK && errno != EAGAIN && errno != EINTR) {
            const int native = errno; ::close(p->fd);
            return std::unexpected(error(ErrorCode::system, "FileLock::lock", "Lock operation failed", native));
        }
#endif
        if (p->locked) { destination.close(); destination.impl_ = std::move(p); return true; }
        if (std::chrono::steady_clock::now() >= deadline) {
#ifdef _WIN32
            CloseHandle(p->handle);
#else
            ::close(p->fd);
#endif
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}
} // namespace cx::ipc
