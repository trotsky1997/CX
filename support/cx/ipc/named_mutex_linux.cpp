// SPDX-License-Identifier: Apache-2.0
#include "named_mutex.hpp"

#ifndef __linux__
#error "named_mutex_linux.cpp requires Linux"
#endif

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <exception>
#include <fcntl.h>
#include <pthread.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>
#include <utility>

namespace cx::ipc {
namespace {
using Clock = std::chrono::steady_clock;
constexpr std::uint64_t ready_marker = 0x43584d5554455831ULL;
struct SharedState {
    std::uint64_t marker;
    pthread_mutex_t mutex;
};

Error make_error(ErrorCode code, const char* op, int native = 0, const char* message = nullptr) {
    return {code, op, message ? message : (native ? std::strerror(native) : "operation failed"), native};
}
Error native_error(const char* op, int rc = errno) {
    ErrorCode code = ErrorCode::system;
    if (rc == ENOENT) code = ErrorCode::not_found;
    else if (rc == EEXIST) code = ErrorCode::already_exists;
    else if (rc == EACCES || rc == EPERM) code = ErrorCode::permission;
    else if (rc == EINTR) code = ErrorCode::interrupted;
    return make_error(code, op, rc);
}
Result<std::string> object_name(std::string_view name) {
    if (name.empty() || name.size() > 200)
        return std::unexpected(make_error(ErrorCode::invalid_endpoint, "name", 0, "invalid name length"));
    for (unsigned char c : name) {
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.'))
            return std::unexpected(make_error(ErrorCode::invalid_endpoint, "name", 0, "invalid name character"));
    }
    return std::string("/cx-mutex-") + std::string(name);
}
} // namespace

struct NamedMutex::Impl {
    int fd = -1;
    void* address = MAP_FAILED;
    std::string name;
    pid_t creator = 0;
    dev_t device{};
    ino_t inode{};
    bool held = false;
    pthread_t thread{};
    pid_t holder_process = 0;

    SharedState* state() const noexcept { return static_cast<SharedState*>(address); }
    ~Impl() {
        if (held && holder_process == ::getpid()) {
            if (!pthread_equal(thread, pthread_self()) || pthread_mutex_unlock(&state()->mutex) != 0)
                std::terminate();
        }
        // Only the creating process removes the name. Existing mappings remain valid.
        // Cooperative users must not independently unlink or replace this name.
        if (creator != 0 && creator == ::getpid()) {
            int check = ::shm_open(name.c_str(), O_RDONLY | O_CLOEXEC, 0);
            if (check >= 0) {
                struct stat st{};
                if (::fstat(check, &st) == 0 && st.st_dev == device && st.st_ino == inode)
                    ::shm_unlink(name.c_str());
                ::close(check);
            }
        }
        if (address != MAP_FAILED) ::munmap(address, sizeof(SharedState));
        if (fd >= 0) ::close(fd);
        // Do not destroy the shared pthread mutex while other mappings may exist.
    }
};

NamedMutex::NamedMutex() = default;
NamedMutex::NamedMutex(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
NamedMutex::~NamedMutex() = default;
NamedMutex::NamedMutex(NamedMutex&&) noexcept = default;
NamedMutex& NamedMutex::operator=(NamedMutex&&) noexcept = default;

Result<NamedMutex> NamedMutex::create(std::string_view logical) {
    auto name = object_name(logical);
    if (!name) return std::unexpected(name.error());
    auto impl = std::make_unique<Impl>();
    impl->name = std::move(*name);
    impl->fd = ::shm_open(impl->name.c_str(), O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (impl->fd < 0) return std::unexpected(native_error("shm_open create"));
    struct stat st{};
    if (::fstat(impl->fd, &st) != 0) {
        auto e = native_error("fstat");
        ::shm_unlink(impl->name.c_str());
        return std::unexpected(e);
    }
    impl->device = st.st_dev;
    impl->inode = st.st_ino;
    impl->creator = ::getpid();
    if (::fchmod(impl->fd, 0600) != 0) return std::unexpected(native_error("fchmod"));
    if (::ftruncate(impl->fd, sizeof(SharedState)) != 0) return std::unexpected(native_error("ftruncate"));
    impl->address = ::mmap(nullptr, sizeof(SharedState), PROT_READ | PROT_WRITE, MAP_SHARED, impl->fd, 0);
    if (impl->address == MAP_FAILED) return std::unexpected(native_error("mmap"));
    // A newly extended shm object is zero-filled. The marker stays zero until
    // initialization completes, and is accessed exclusively with atomic operations.
    pthread_mutexattr_t attr;
    int rc = pthread_mutexattr_init(&attr);
    if (rc != 0) return std::unexpected(native_error("mutexattr_init", rc));
    rc = pthread_mutexattr_setpshared(&attr, PTHREAD_PROCESS_SHARED);
    if (rc == 0) rc = pthread_mutexattr_setrobust(&attr, PTHREAD_MUTEX_ROBUST);
    if (rc == 0) rc = pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_ERRORCHECK);
    if (rc == 0) rc = pthread_mutex_init(&impl->state()->mutex, &attr);
    pthread_mutexattr_destroy(&attr);
    if (rc != 0) return std::unexpected(native_error("mutex_init", rc));
    __atomic_store_n(&impl->state()->marker, ready_marker, __ATOMIC_RELEASE);
    return NamedMutex(std::move(impl));
}

Result<NamedMutex> NamedMutex::open(std::string_view logical) {
    auto name = object_name(logical);
    if (!name) return std::unexpected(name.error());
    auto impl = std::make_unique<Impl>();
    impl->name = std::move(*name);
    impl->fd = ::shm_open(impl->name.c_str(), O_RDWR | O_CLOEXEC, 0);
    if (impl->fd < 0) return std::unexpected(native_error("shm_open"));
    // Creation exposes the name before sizing and initialization. Bound the
    // publication wait even if the creator exits before publishing.
    const auto deadline = Clock::now() + std::chrono::seconds(1);
    for (;;) {
        struct stat st{};
        if (::fstat(impl->fd, &st) != 0) return std::unexpected(native_error("fstat"));
        if (st.st_uid != ::geteuid() || (st.st_mode & 0077) != 0 || !S_ISREG(st.st_mode))
            return std::unexpected(make_error(ErrorCode::permission, "open", 0, "foreign or insecure object"));
        if (st.st_size != 0 && st.st_size != static_cast<off_t>(sizeof(SharedState)))
            return std::unexpected(make_error(ErrorCode::invalid_endpoint, "open", 0, "incompatible object size"));
        if (st.st_size == static_cast<off_t>(sizeof(SharedState))) {
            if (impl->address == MAP_FAILED) {
                impl->address = ::mmap(nullptr, sizeof(SharedState), PROT_READ | PROT_WRITE, MAP_SHARED, impl->fd, 0);
                if (impl->address == MAP_FAILED) return std::unexpected(native_error("mmap"));
            }
            auto marker = __atomic_load_n(&impl->state()->marker, __ATOMIC_ACQUIRE);
            if (marker == ready_marker) return NamedMutex(std::move(impl));
            if (marker != 0)
                return std::unexpected(make_error(ErrorCode::invalid_endpoint, "open", 0, "incompatible mutex version"));
        }
        if (Clock::now() >= deadline)
            return std::unexpected(make_error(ErrorCode::timeout, "open", 0, "mutex publication timed out"));
        std::this_thread::sleep_until(std::min(deadline, Clock::now() + std::chrono::milliseconds(5)));
    }
}

Result<MutexAcquire> NamedMutex::lock_for(std::chrono::milliseconds timeout, std::stop_token stop) {
    if (!valid()) return std::unexpected(make_error(ErrorCode::closed, "lock_for"));
    if (impl_->held) return std::unexpected(make_error(ErrorCode::would_block, "lock_for", 0, "instance already owns a lock"));
    if (timeout < std::chrono::milliseconds::zero())
        return std::unexpected(make_error(ErrorCode::invalid_endpoint, "lock_for", 0, "negative timeout"));
    const auto start = Clock::now();
    const auto maximum = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::time_point::max() - start);
    const auto deadline = timeout >= maximum ? Clock::time_point::max() : start + timeout;
    bool first = true;
    for (;;) {
        if (stop.stop_requested()) return std::unexpected(make_error(ErrorCode::interrupted, "lock_for"));
        if (!first && Clock::now() >= deadline) return MutexAcquire::timeout;
        first = false;
        int rc = pthread_mutex_trylock(&impl_->state()->mutex);
        if (rc == 0 || rc == EOWNERDEAD) {
            if (rc == EOWNERDEAD) {
                int consistent = pthread_mutex_consistent(&impl_->state()->mutex);
                if (consistent != 0) {
                    pthread_mutex_unlock(&impl_->state()->mutex);
                    return std::unexpected(native_error("mutex_consistent", consistent));
                }
            }
            impl_->held = true;
            impl_->thread = pthread_self();
            impl_->holder_process = ::getpid();
            return rc == EOWNERDEAD ? MutexAcquire::acquired_after_owner_exit : MutexAcquire::acquired;
        }
        if (rc != EBUSY && rc != EDEADLK) return std::unexpected(native_error("mutex_trylock", rc));
        auto now = Clock::now();
        if (now >= deadline) return MutexAcquire::timeout;
        std::this_thread::sleep_until(std::min(deadline, now + std::chrono::milliseconds(10)));
    }
}

Result<void> NamedMutex::unlock() {
    if (!valid()) return std::unexpected(make_error(ErrorCode::closed, "unlock"));
    if (!impl_->held || impl_->holder_process != ::getpid() || !pthread_equal(impl_->thread, pthread_self()))
        return std::unexpected(make_error(ErrorCode::permission, "unlock", 0, "current thread does not own this instance"));
    int rc = pthread_mutex_unlock(&impl_->state()->mutex);
    if (rc != 0) return std::unexpected(native_error("mutex_unlock", rc));
    impl_->held = false;
    return {};
}

bool NamedMutex::owns_lock() const noexcept {
    return impl_ && impl_->held && impl_->holder_process == ::getpid() && pthread_equal(impl_->thread, pthread_self());
}
bool NamedMutex::valid() const noexcept { return impl_ && impl_->address != MAP_FAILED; }
void NamedMutex::close() noexcept { impl_.reset(); }

} // namespace cx::ipc
