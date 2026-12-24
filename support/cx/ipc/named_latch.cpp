// SPDX-License-Identifier: Apache-2.0
#include "named_latch.hpp"
#include "named_event.hpp"
#include "named_mutex.hpp"
#include "shared_memory.hpp"
#include <limits>
#include <string>
#include <utility>

namespace cx::ipc {
namespace {
constexpr std::size_t count_size = sizeof(std::uint32_t);

std::unexpected<Error> failure(ErrorCode code, const char* operation, const char* message) {
    return std::unexpected(Error{code, operation, message, 0});
}

bool valid_name(std::string_view name) {
    return !name.empty() && name.find('\0') == std::string_view::npos;
}

void write_count(::cx::MutableBytes bytes, std::uint32_t count) noexcept {
    for (unsigned i = 0; i < count_size; ++i)
        bytes[i] = static_cast<std::byte>((count >> (8 * i)) & 0xffu);
}

std::uint32_t read_count(::cx::Bytes bytes) noexcept {
    std::uint32_t count = 0;
    for (unsigned i = 0; i < count_size; ++i)
        count |= std::to_integer<std::uint32_t>(bytes[i]) << (8 * i);
    return count;
}

Result<void> acquire(NamedMutex& mutex, std::chrono::milliseconds timeout,
                     std::stop_token stop, const char* operation) {
    if (timeout.count() < 0)
        return failure(ErrorCode::limit, operation, "Negative timeout");
    auto result = mutex.lock_for(timeout, stop);
    if (!result) return std::unexpected(result.error());
    if (result.value() == MutexAcquire::timeout)
        return failure(ErrorCode::timeout, operation, "Timed out acquiring latch mutex");
    if (result.value() == MutexAcquire::acquired_after_owner_exit)
        return failure(ErrorCode::interrupted, operation, "Latch mutex owner exited; latch state may require recovery");
    return {};
}

class Unlock {
    NamedMutex* mutex_;
public:
    explicit Unlock(NamedMutex& mutex) noexcept : mutex_(&mutex) {}
    ~Unlock() { if (mutex_) (void)mutex_->unlock(); }
    void release() noexcept { mutex_ = nullptr; }
};
} // namespace

struct NamedLatch::Impl {
    SharedMemory memory;
    NamedMutex mutex;
    NamedEvent event;
    std::string base;
    Impl(SharedMemory m, NamedMutex x, NamedEvent e, std::string b)
        : memory(std::move(m)), mutex(std::move(x)), event(std::move(e)), base(std::move(b)) {}
};

NamedLatch::NamedLatch() = default;
NamedLatch::NamedLatch(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
NamedLatch::~NamedLatch() = default;
NamedLatch::NamedLatch(NamedLatch&&) noexcept = default;
NamedLatch& NamedLatch::operator=(NamedLatch&&) noexcept = default;

Result<NamedLatch> NamedLatch::create(std::string_view name, std::uint32_t initial_count) {
    if (!valid_name(name)) return failure(ErrorCode::limit, "latch.create", "Invalid name");
    const std::string base(name);
    auto memory = SharedMemory::create(base + ".count", count_size);
    if (!memory) return std::unexpected(memory.error());
    auto bytes = memory.value().writable_bytes();
    if (!bytes) return std::unexpected(bytes.error());
    write_count(bytes.value(), initial_count);
    auto mutex = NamedMutex::create(base + ".mutex");
    if (!mutex) return std::unexpected(mutex.error());
    auto event = NamedEvent::create(base + ".event", EventReset::manual, initial_count == 0);
    if (!event) return std::unexpected(event.error());
    return NamedLatch(std::make_unique<Impl>(std::move(memory.value()),
        std::move(mutex.value()), std::move(event.value()), base));
}

Result<NamedLatch> NamedLatch::open(std::string_view name) {
    if (!valid_name(name)) return failure(ErrorCode::limit, "latch.open", "Invalid name");
    const std::string base(name);
    auto memory = SharedMemory::open(base + ".count", count_size, MappingAccess::read_write);
    if (!memory) return std::unexpected(memory.error());
    auto mutex = NamedMutex::open(base + ".mutex");
    if (!mutex) return std::unexpected(mutex.error());
    auto event = NamedEvent::open(base + ".event", EventReset::manual);
    if (!event) return std::unexpected(event.error());
    return NamedLatch(std::make_unique<Impl>(std::move(memory.value()),
        std::move(mutex.value()), std::move(event.value()), base));
}

Result<void> NamedLatch::count_down(std::uint32_t n) {
    if (!valid()) return failure(ErrorCode::closed, "latch.count_down", "Latch closed");
    auto locked = acquire(impl_->mutex, std::chrono::milliseconds::max(), {}, "latch.count_down");
    if (!locked) return std::unexpected(locked.error());
    Unlock unlock(impl_->mutex);
    auto bytes = impl_->memory.writable_bytes();
    if (!bytes) return std::unexpected(bytes.error());
    const auto current = read_count(bytes.value());
    const auto next = n >= current ? 0u : current - n;
    write_count(bytes.value(), next);
    if (next == 0) return impl_->event.signal();
    return {};
}

Result<bool> NamedLatch::wait_for(std::chrono::milliseconds timeout, std::stop_token stop) {
    if (!valid()) return failure(ErrorCode::closed, "latch.wait_for", "Latch closed");
    return impl_->event.wait_for(timeout, stop);
}

Result<std::uint32_t> NamedLatch::count() const {
    if (!valid()) return failure(ErrorCode::closed, "latch.count", "Latch closed");
    auto& mutex = const_cast<NamedMutex&>(impl_->mutex);
    auto locked = acquire(mutex, std::chrono::milliseconds::max(), {}, "latch.count");
    if (!locked) return std::unexpected(locked.error());
    Unlock unlock(mutex);
    return read_count(impl_->memory.bytes());
}

bool NamedLatch::valid() const noexcept {
    return impl_ && impl_->memory.valid() && impl_->mutex.valid() && impl_->event.valid();
}
void NamedLatch::close() noexcept { impl_.reset(); }

} // namespace cx::ipc
