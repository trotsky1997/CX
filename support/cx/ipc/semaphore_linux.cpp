// SPDX-License-Identifier: Apache-2.0
#include "semaphore.hpp"

#include <algorithm>
#include <cerrno>
#include <climits>
#include <ctime>
#include <fcntl.h>
#include <limits>
#include <semaphore.h>
#include <string>
#include <system_error>
#include <utility>

namespace cx::ipc {
namespace {

Error error(ErrorCode code, const char* operation, int native = 0) {
    return {code, operation, native ? std::system_category().message(native) : "", native};
}

Result<std::string> native_name(std::string_view logical) {
    if (logical.empty() || logical.find('/') != std::string_view::npos ||
        logical.find('\0') != std::string_view::npos)
        return std::unexpected(error(ErrorCode::invalid_endpoint, "semaphore name"));
    return "/cx-" + std::string(logical);
}

Error system_error(const char* operation, int value = errno) {
    ErrorCode code = ErrorCode::system;
    if (value == ENOENT) code = ErrorCode::not_found;
    else if (value == EEXIST) code = ErrorCode::already_exists;
    else if (value == EACCES || value == EPERM) code = ErrorCode::permission;
    else if (value == EOVERFLOW) code = ErrorCode::limit;
    return error(code, operation, value);
}

bool add_ms(timespec& ts, std::chrono::milliseconds duration) {
    const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(duration);
    const auto nanos = std::chrono::duration_cast<std::chrono::nanoseconds>(duration - seconds);
    if (seconds.count() > std::numeric_limits<time_t>::max() - ts.tv_sec) return false;
    ts.tv_sec += static_cast<time_t>(seconds.count());
    ts.tv_nsec += static_cast<long>(nanos.count());
    if (ts.tv_nsec >= 1'000'000'000L) {
        if (ts.tv_sec == std::numeric_limits<time_t>::max()) return false;
        ++ts.tv_sec;
        ts.tv_nsec -= 1'000'000'000L;
    }
    return true;
}

} // namespace

struct NamedSemaphore::Impl {
    sem_t* handle = SEM_FAILED;
    std::string name;
    bool owner = false;
    ~Impl() {
        if (handle != SEM_FAILED) sem_close(handle);
        if (owner) sem_unlink(name.c_str());
    }
};

NamedSemaphore::NamedSemaphore() = default;
NamedSemaphore::NamedSemaphore(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
NamedSemaphore::~NamedSemaphore() = default;
NamedSemaphore::NamedSemaphore(NamedSemaphore&&) noexcept = default;
NamedSemaphore& NamedSemaphore::operator=(NamedSemaphore&&) noexcept = default;

unsigned NamedSemaphore::platform_maximum() noexcept { return static_cast<unsigned>(SEM_VALUE_MAX); }

Result<NamedSemaphore> NamedSemaphore::create(std::string_view logical_name, unsigned initial,
                                               unsigned maximum) {
    if (maximum != platform_maximum())
        return std::unexpected(error(ErrorCode::unsupported, "semaphore maximum"));
    if (initial > maximum)
        return std::unexpected(error(ErrorCode::limit, "semaphore initial value"));
    auto name = native_name(logical_name);
    if (!name) return std::unexpected(name.error());
    sem_t* handle = sem_open(name->c_str(), O_CREAT | O_EXCL, 0600, initial);
    if (handle == SEM_FAILED) return std::unexpected(system_error("sem_open create"));
    auto impl = std::make_unique<Impl>();
    impl->handle = handle;
    impl->name = std::move(*name);
    impl->owner = true;
    return NamedSemaphore(std::move(impl));
}

Result<NamedSemaphore> NamedSemaphore::open(std::string_view logical_name, unsigned maximum) {
    if (maximum != static_cast<unsigned>(SEM_VALUE_MAX))
        return std::unexpected(error(ErrorCode::unsupported, "semaphore maximum"));
    auto name = native_name(logical_name);
    if (!name) return std::unexpected(name.error());
    sem_t* handle = sem_open(name->c_str(), 0);
    if (handle == SEM_FAILED) return std::unexpected(system_error("sem_open"));
    auto impl = std::make_unique<Impl>();
    impl->handle = handle;
    impl->name = std::move(*name);
    return NamedSemaphore(std::move(impl));
}

Result<bool> NamedSemaphore::wait_for(std::chrono::milliseconds timeout, std::stop_token stop) {
    if (!valid()) return std::unexpected(error(ErrorCode::closed, "sem_wait"));
    if (timeout < std::chrono::milliseconds::zero())
        return std::unexpected(error(ErrorCode::invalid_endpoint, "wait timeout"));
    if (stop.stop_requested()) return std::unexpected(error(ErrorCode::interrupted, "sem_wait"));
    if (sem_trywait(impl_->handle) == 0) return true;
    if (errno != EAGAIN && errno != EINTR) return std::unexpected(system_error("sem_trywait"));
    if (timeout == std::chrono::milliseconds::zero()) return false;
    using clock = std::chrono::steady_clock;
    const auto start = clock::now();
    const auto max_delta = clock::time_point::max() - start;
    const auto requested = std::chrono::duration_cast<clock::duration>(timeout);
    const auto deadline = requested > max_delta ? clock::time_point::max() : start + requested;
    constexpr auto slice = std::chrono::milliseconds(50);

    for (;;) {
        if (stop.stop_requested())
            return std::unexpected(error(ErrorCode::interrupted, "sem_wait"));
        const auto now = clock::now();
        if (now >= deadline) return false;
        const auto remaining = std::chrono::ceil<std::chrono::milliseconds>(deadline - now);
        const auto chunk = std::min(remaining, slice);
        timespec absolute{};
        if (clock_gettime(CLOCK_REALTIME, &absolute) != 0)
            return std::unexpected(system_error("clock_gettime"));
        if (!add_ms(absolute, chunk))
            return std::unexpected(error(ErrorCode::limit, "sem_timedwait deadline"));
        if (sem_timedwait(impl_->handle, &absolute) == 0) return true;
        const int e = errno;
        if (e == EINTR || e == ETIMEDOUT) continue;
        return std::unexpected(system_error("sem_timedwait", e));
    }
}

Result<void> NamedSemaphore::post(unsigned count) {
    if (!valid()) return std::unexpected(error(ErrorCode::closed, "sem_post"));
    for (unsigned i = 0; i < count; ++i)
        if (sem_post(impl_->handle) != 0) return std::unexpected(system_error("sem_post"));
    return {};
}

bool NamedSemaphore::valid() const noexcept {
    return impl_ && impl_->handle != SEM_FAILED;
}

void NamedSemaphore::close() noexcept { impl_.reset(); }

} // namespace cx::ipc
