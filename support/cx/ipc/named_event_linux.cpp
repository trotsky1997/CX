// SPDX-License-Identifier: Apache-2.0
#include "named_event.hpp"

#ifndef __linux__
#error "named_event_linux.cpp requires Linux"
#endif

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <pthread.h>
#include <string>
#include <string_view>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <utility>

namespace cx::ipc {
namespace {

Error make_error(ErrorCode code, const char* operation, int native = 0,
                 const char* message = nullptr) {
    return {code, operation,
            message ? message : (native ? std::strerror(native) : "operation failed"), native};
}

Error system_error(const char* operation, int value = errno) {
    ErrorCode code = ErrorCode::system;
    if (value == ENOENT) code = ErrorCode::not_found;
    else if (value == EEXIST) code = ErrorCode::already_exists;
    else if (value == EACCES || value == EPERM) code = ErrorCode::permission;
    else if (value == EINTR) code = ErrorCode::interrupted;
    return make_error(code, operation, value);
}

Result<std::string> object_name(std::string_view logical) {
    if (logical.empty() || logical.size() > 200)
        return std::unexpected(make_error(ErrorCode::invalid_endpoint, "name", 0, "invalid event name length"));
    for (unsigned char c : logical)
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.'))
            return std::unexpected(make_error(ErrorCode::invalid_endpoint, "name", 0, "invalid event name"));
    return std::string("/cx-event-") + std::string(logical);
}

constexpr std::uint64_t magic = 0x43584556454e5431ULL;
struct SharedState {
    std::uint64_t marker;
    std::uint32_t reset_mode;
    std::uint32_t signalled;
    pthread_mutex_t mutex;
    pthread_cond_t condition;
};
static_assert(alignof(SharedState) >= alignof(pthread_mutex_t));

Error pthread_error(const char* op, int rc) {
    if (rc == EOWNERDEAD)
        return make_error(ErrorCode::system, op, rc, "shared event mutex owner died; state is not recoverable");
    return make_error(rc == ENOTRECOVERABLE ? ErrorCode::system : ErrorCode::system,
                      op, rc, rc == ENOTRECOVERABLE ? "shared event mutex is not recoverable" : nullptr);
}

bool add_ms(timespec& ts, std::chrono::milliseconds duration) {
    auto sec = std::chrono::duration_cast<std::chrono::seconds>(duration);
    auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(duration - sec);
    ts.tv_sec += static_cast<time_t>(sec.count());
    ts.tv_nsec += static_cast<long>(ns.count());
    if (ts.tv_nsec >= 1'000'000'000L) { ++ts.tv_sec; ts.tv_nsec -= 1'000'000'000L; }
    return true;
}

} // namespace

struct NamedEvent::Impl {
    int fd = -1;
    void* address = MAP_FAILED;
    std::size_t length = sizeof(SharedState);
    std::string name;
    bool owner = false;
    dev_t device{};
    ino_t inode{};
    SharedState* state() const noexcept { return static_cast<SharedState*>(address); }
    ~Impl() {
        if (address != MAP_FAILED) ::munmap(address, length);
        if (fd >= 0) ::close(fd);
        if (owner && !name.empty()) {
            int check = ::shm_open(name.c_str(), O_RDONLY | O_CLOEXEC, 0);
            if (check >= 0) {
                struct stat st{};
                if (::fstat(check, &st) == 0 && st.st_dev == device && st.st_ino == inode)
                    ::shm_unlink(name.c_str());
                ::close(check);
            }
        }
    }
};

NamedEvent::NamedEvent() = default;
NamedEvent::NamedEvent(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
NamedEvent::~NamedEvent() = default;
NamedEvent::NamedEvent(NamedEvent&&) noexcept = default;
NamedEvent& NamedEvent::operator=(NamedEvent&&) noexcept = default;

Result<NamedEvent> NamedEvent::create(std::string_view logical, EventReset mode, bool initially_signalled) {
    auto name = object_name(logical);
    if (!name) return std::unexpected(name.error());
    int fd = ::shm_open(name->c_str(), O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (fd < 0) return std::unexpected(system_error("shm_open create"));
    auto fail = [&](Error e) -> Result<NamedEvent> {
        ::close(fd); ::shm_unlink(name->c_str()); return std::unexpected(std::move(e));
    };
    if (::fchmod(fd, 0600) != 0) return fail(system_error("fchmod"));
    if (::ftruncate(fd, static_cast<off_t>(sizeof(SharedState))) != 0) return fail(system_error("ftruncate"));
    void* address = ::mmap(nullptr, sizeof(SharedState), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (address == MAP_FAILED) return fail(system_error("mmap"));
    auto* s = static_cast<SharedState*>(address);
    std::memset(s, 0, sizeof(*s));
    pthread_mutexattr_t ma; pthread_condattr_t ca;
    int rc = pthread_mutexattr_init(&ma);
    if (rc != 0) { ::munmap(address, sizeof(*s)); return fail(pthread_error("mutexattr_init", rc)); }
    rc = pthread_mutexattr_setpshared(&ma, PTHREAD_PROCESS_SHARED);
    if (rc == 0) rc = pthread_mutexattr_setrobust(&ma, PTHREAD_MUTEX_ROBUST);
    if (rc == 0) rc = pthread_mutex_init(&s->mutex, &ma);
    pthread_mutexattr_destroy(&ma);
    if (rc != 0) { ::munmap(address, sizeof(*s)); return fail(pthread_error("mutex_init", rc)); }
    rc = pthread_condattr_init(&ca);
    if (rc != 0) { pthread_mutex_destroy(&s->mutex); ::munmap(address, sizeof(*s)); return fail(pthread_error("condattr_init", rc)); }
    rc = pthread_condattr_setpshared(&ca, PTHREAD_PROCESS_SHARED);
    if (rc == 0) rc = pthread_condattr_setclock(&ca, CLOCK_MONOTONIC);
    if (rc == 0) rc = pthread_cond_init(&s->condition, &ca);
    pthread_condattr_destroy(&ca);
    if (rc != 0) { pthread_mutex_destroy(&s->mutex); ::munmap(address, sizeof(*s)); return fail(pthread_error("cond_init", rc)); }
    s->reset_mode = mode == EventReset::manual ? 1u : 0u;
    s->signalled = initially_signalled ? 1u : 0u;
    __atomic_store_n(&s->marker, magic, __ATOMIC_RELEASE);
    struct stat st{};
    if (::fstat(fd, &st) != 0) { pthread_cond_destroy(&s->condition); pthread_mutex_destroy(&s->mutex); ::munmap(address, sizeof(*s)); return fail(system_error("fstat")); }
    auto impl = std::make_unique<Impl>();
    impl->fd = fd; impl->address = address; impl->name = std::move(*name); impl->owner = true;
    impl->device = st.st_dev; impl->inode = st.st_ino;
    return NamedEvent(std::move(impl));
}

Result<NamedEvent> NamedEvent::open(std::string_view logical, EventReset mode) {
    auto name = object_name(logical);
    if (!name) return std::unexpected(name.error());
    int fd = ::shm_open(name->c_str(), O_RDWR | O_CLOEXEC, 0);
    if (fd < 0) return std::unexpected(system_error("shm_open"));
    struct stat st{};
    if (::fstat(fd, &st) != 0) { auto e = system_error("fstat"); ::close(fd); return std::unexpected(e); }
    if (st.st_size != static_cast<off_t>(sizeof(SharedState)) || (st.st_mode & 0777) != 0600) {
        ::close(fd); return std::unexpected(make_error(ErrorCode::limit, "fstat", 0, "event object size or permissions do not match"));
    }
    void* address = ::mmap(nullptr, sizeof(SharedState), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (address == MAP_FAILED) { auto e = system_error("mmap"); ::close(fd); return std::unexpected(e); }
    auto* s = static_cast<SharedState*>(address);
    if (__atomic_load_n(&s->marker, __ATOMIC_ACQUIRE) != magic ||
        s->reset_mode != (mode == EventReset::manual ? 1u : 0u)) {
        ::munmap(address, sizeof(*s)); ::close(fd);
        return std::unexpected(make_error(ErrorCode::invalid_endpoint, "open", 0, "event is uninitialized or reset mode differs"));
    }
    auto impl = std::make_unique<Impl>(); impl->fd = fd; impl->address = address; impl->name = std::move(*name);
    return NamedEvent(std::move(impl));
}

Result<void> NamedEvent::signal() {
    if (!valid()) return std::unexpected(make_error(ErrorCode::closed, "signal"));
    auto* s = impl_->state(); int rc = pthread_mutex_lock(&s->mutex);
    if (rc != 0) return std::unexpected(pthread_error("mutex_lock", rc));
    s->signalled = 1;
    rc = s->reset_mode ? pthread_cond_broadcast(&s->condition) : pthread_cond_signal(&s->condition);
    int urc = pthread_mutex_unlock(&s->mutex);
    if (rc != 0) return std::unexpected(pthread_error("cond_signal", rc));
    if (urc != 0) return std::unexpected(pthread_error("mutex_unlock", urc));
    return {};
}

Result<void> NamedEvent::reset() {
    if (!valid()) return std::unexpected(make_error(ErrorCode::closed, "reset"));
    auto* s = impl_->state(); int rc = pthread_mutex_lock(&s->mutex);
    if (rc != 0) return std::unexpected(pthread_error("mutex_lock", rc));
    s->signalled = 0; rc = pthread_mutex_unlock(&s->mutex);
    if (rc != 0) return std::unexpected(pthread_error("mutex_unlock", rc));
    return {};
}

Result<bool> NamedEvent::wait_for(std::chrono::milliseconds timeout, std::stop_token stop) {
    if (!valid()) return std::unexpected(make_error(ErrorCode::closed, "wait_for"));
    if (timeout < std::chrono::milliseconds::zero()) return std::unexpected(make_error(ErrorCode::invalid_endpoint, "wait timeout"));
    using clock = std::chrono::steady_clock;
    const auto start = clock::now(); const auto deadline = timeout > std::chrono::duration_cast<std::chrono::milliseconds>(clock::time_point::max() - start) ? clock::time_point::max() : start + timeout;
    constexpr auto slice = std::chrono::milliseconds(25);
    auto* s = impl_->state();
    for (;;) {
        if (stop.stop_requested()) return std::unexpected(make_error(ErrorCode::interrupted, "wait_for"));
        int rc = pthread_mutex_lock(&s->mutex);
        if (rc != 0) return std::unexpected(pthread_error("mutex_lock", rc));
        if (s->signalled) {
            if (!s->reset_mode) s->signalled = 0;
            int urc = pthread_mutex_unlock(&s->mutex);
            if (urc != 0) return std::unexpected(pthread_error("mutex_unlock", urc));
            return true;
        }
        const auto now = clock::now();
        if (now >= deadline) { pthread_mutex_unlock(&s->mutex); return false; }
        auto chunk = std::min(slice, std::chrono::ceil<std::chrono::milliseconds>(deadline - now));
        timespec absolute{};
        if (::clock_gettime(CLOCK_MONOTONIC, &absolute) != 0) { auto e = system_error("clock_gettime"); pthread_mutex_unlock(&s->mutex); return std::unexpected(e); }
        add_ms(absolute, chunk);
        rc = pthread_cond_timedwait(&s->condition, &s->mutex, &absolute);
        int urc = pthread_mutex_unlock(&s->mutex);
        if (rc != 0 && rc != ETIMEDOUT && rc != EINTR) return std::unexpected(pthread_error("cond_timedwait", rc));
        if (urc != 0) return std::unexpected(pthread_error("mutex_unlock", urc));
    }
}

bool NamedEvent::valid() const noexcept { return impl_ && impl_->address != MAP_FAILED; }
void NamedEvent::close() noexcept { impl_.reset(); }

} // namespace cx::ipc
