// SPDX-License-Identifier: Apache-2.0
#include "shared_record.hpp"
#include "named_mutex.hpp"
#include "shared_memory.hpp"
#include <algorithm>
#include <limits>
#include <string>
#include <utility>

namespace cx::ipc {
namespace {

// Fixed little-endian wire format, independent of structure padding.
constexpr std::size_t header_size = 32;
constexpr std::uint32_t record_magic = 0x43585231u;
constexpr std::uint32_t record_version = 1;
constexpr std::size_t magic_offset = 0;
constexpr std::size_t version_offset = 4;
constexpr std::size_t capacity_offset = 8;
constexpr std::size_t generation_offset = 16;
constexpr std::size_t length_offset = 24;

std::unexpected<Error> failure(ErrorCode code, const char* operation, const char* message) {
    return std::unexpected(Error{code, operation, message, 0});
}

bool valid_parameters(std::string_view name, std::size_t capacity) noexcept {
    return !name.empty() && name.find('\0') == std::string_view::npos &&
           capacity > 0 && capacity <= std::numeric_limits<std::uint32_t>::max() &&
           capacity <= std::numeric_limits<std::size_t>::max() - header_size;
}

void write_number(::cx::MutableBytes bytes, std::size_t offset,
                  std::uint64_t value, unsigned width) noexcept {
    for (unsigned i = 0; i < width; ++i)
        bytes[offset + i] = static_cast<std::byte>((value >> (8 * i)) & 0xffu);
}

std::uint64_t read_number(::cx::Bytes bytes, std::size_t offset, unsigned width) noexcept {
    std::uint64_t value = 0;
    for (unsigned i = 0; i < width; ++i)
        value |= std::to_integer<std::uint64_t>(bytes[offset + i]) << (8 * i);
    return value;
}

bool valid_header(::cx::Bytes bytes, std::size_t capacity) noexcept {
    if (bytes.size() < header_size || bytes.size() - header_size != capacity) return false;
    if (read_number(bytes, magic_offset, 4) != record_magic ||
        read_number(bytes, version_offset, 4) != record_version ||
        read_number(bytes, capacity_offset, 8) != capacity) return false;
    const auto generation = read_number(bytes, generation_offset, 8);
    const auto length = read_number(bytes, length_offset, 8);
    return length <= capacity && (generation != 0 || length == 0);
}

// Release on exceptions and early returns. Explicit release reports OS errors.
class Lock {
    NamedMutex* mutex_;
public:
    explicit Lock(NamedMutex& mutex) noexcept : mutex_(&mutex) {}
    Lock(const Lock&) = delete;
    Lock& operator=(const Lock&) = delete;
    ~Lock() { if (mutex_) (void)mutex_->unlock(); }
    Result<void> release() {
        auto* mutex = std::exchange(mutex_, nullptr);
        return mutex->unlock();
    }
};

} // namespace

struct SharedRecord::Impl {
    SharedMemory memory;
    NamedMutex mutex;
    std::size_t capacity;

    Impl(SharedMemory m, NamedMutex n, std::size_t c)
        : memory(std::move(m)), mutex(std::move(n)), capacity(c) {}

    Result<void> acquire(std::chrono::milliseconds timeout, std::stop_token stop,
                         const char* operation) {
        if (timeout.count() < 0)
            return failure(ErrorCode::limit, operation, "Negative timeout");
        if (stop.stop_requested())
            return failure(ErrorCode::interrupted, operation, "Operation stopped");
        auto result = mutex.lock_for(timeout, stop);
        if (!result) return std::unexpected(result.error());
        if (result.value() == MutexAcquire::timeout)
            return failure(ErrorCode::timeout, operation, "Timed out");
        if (result.value() == MutexAcquire::acquired_after_owner_exit) {
            // The previous owner may have left a partial write. Invalidate the
            // record while holding the mutex so later operations reject it.
            Lock lock(mutex);
            auto bytes = memory.writable_bytes();
            if (!bytes) return std::unexpected(bytes.error());
            write_number(bytes.value(), magic_offset, 0, 4);
            auto released = lock.release();
            if (!released) return std::unexpected(released.error());
            return failure(ErrorCode::invalid_frame, operation, "Previous mutex owner exited");
        }
        return {};
    }
};

SharedRecord::SharedRecord() = default;
SharedRecord::SharedRecord(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
SharedRecord::~SharedRecord() = default;
SharedRecord::SharedRecord(SharedRecord&&) noexcept = default;
SharedRecord& SharedRecord::operator=(SharedRecord&&) noexcept = default;

Result<SharedRecord> SharedRecord::create(std::string_view name, std::size_t capacity) {
    if (!valid_parameters(name, capacity))
        return failure(ErrorCode::limit, "shared_record.create", "Invalid name or capacity");
    const std::string base(name);
    auto memory = SharedMemory::create(base + ".record.mem", header_size + capacity);
    if (!memory) return std::unexpected(memory.error());
    auto bytes = memory.value().writable_bytes();
    if (!bytes) return std::unexpected(bytes.error());
    // Initialize before creating the mutex. Openers cannot acquire the mutex
    // until the header is ready. A concurrent open during creation may fail.
    write_number(bytes.value(), magic_offset, record_magic, 4);
    write_number(bytes.value(), version_offset, record_version, 4);
    write_number(bytes.value(), capacity_offset, capacity, 8);
    write_number(bytes.value(), generation_offset, 0, 8);
    write_number(bytes.value(), length_offset, 0, 8);
    auto mutex = NamedMutex::create(base + ".record.mutex");
    if (!mutex) return std::unexpected(mutex.error());
    return SharedRecord(std::make_unique<Impl>(std::move(memory.value()),
                                             std::move(mutex.value()), capacity));
}

Result<SharedRecord> SharedRecord::open(std::string_view name, std::size_t capacity,
                                        std::chrono::milliseconds timeout, std::stop_token stop) {
    if (!valid_parameters(name, capacity))
        return failure(ErrorCode::limit, "shared_record.open", "Invalid name or capacity");
    if (timeout.count() < 0)
        return failure(ErrorCode::limit, "shared_record.open", "Negative timeout");
    if (stop.stop_requested())
        return failure(ErrorCode::interrupted, "shared_record.open", "Operation stopped");
    const std::string base(name);
    auto memory = SharedMemory::open(base + ".record.mem", header_size + capacity,
                                     MappingAccess::read_write);
    if (!memory) return std::unexpected(memory.error());
    auto mutex = NamedMutex::open(base + ".record.mutex");
    if (!mutex) return std::unexpected(mutex.error());
    auto impl = std::make_unique<Impl>(std::move(memory.value()), std::move(mutex.value()), capacity);
    auto acquired = impl->acquire(timeout, stop, "shared_record.open");
    if (!acquired) return std::unexpected(acquired.error());
    {
        Lock lock(impl->mutex);
        if (!valid_header(impl->memory.bytes(), capacity))
            return failure(ErrorCode::invalid_frame, "shared_record.open", "Invalid record header");
        auto released = lock.release();
        if (!released) return std::unexpected(released.error());
    }
    return SharedRecord(std::move(impl));
}

Result<void> SharedRecord::publish(::cx::Bytes payload, std::chrono::milliseconds timeout,
                                    std::stop_token stop) {
    if (!valid()) return failure(ErrorCode::closed, "shared_record.publish", "Record closed");
    if (payload.size() > impl_->capacity)
        return failure(ErrorCode::limit, "shared_record.publish", "Payload exceeds capacity");
    auto acquired = impl_->acquire(timeout, stop, "shared_record.publish");
    if (!acquired) return std::unexpected(acquired.error());
    Lock lock(impl_->mutex);
    auto writable = impl_->memory.writable_bytes();
    if (!writable) return std::unexpected(writable.error());
    auto bytes = writable.value();
    if (!valid_header(bytes, impl_->capacity))
        return failure(ErrorCode::invalid_frame, "shared_record.publish", "Invalid record header");
    const auto generation = read_number(bytes, generation_offset, 8);
    if (generation == std::numeric_limits<std::uint64_t>::max())
        return failure(ErrorCode::limit, "shared_record.publish", "Generation exhausted");
    if (!payload.empty())
        std::copy(payload.begin(), payload.end(), bytes.begin() + header_size);
    write_number(bytes, length_offset, payload.size(), 8);
    write_number(bytes, generation_offset, generation + 1, 8);
    // An unlock failure is reported even though the value has been written.
    return lock.release();
}

Result<std::optional<SharedRecordSnapshot>> SharedRecord::read(std::chrono::milliseconds timeout,
                                                              std::stop_token stop) {
    if (!valid()) return failure(ErrorCode::closed, "shared_record.read", "Record closed");
    auto acquired = impl_->acquire(timeout, stop, "shared_record.read");
    if (!acquired) return std::unexpected(acquired.error());
    Lock lock(impl_->mutex);
    auto bytes = impl_->memory.bytes();
    if (!valid_header(bytes, impl_->capacity))
        return failure(ErrorCode::invalid_frame, "shared_record.read", "Invalid record header");
    const auto generation = read_number(bytes, generation_offset, 8);
    std::optional<SharedRecordSnapshot> snapshot;
    if (generation != 0) {
        const auto length = static_cast<std::size_t>(read_number(bytes, length_offset, 8));
        snapshot.emplace(SharedRecordSnapshot{generation, ::cx::Buffer::copy(bytes.subspan(header_size, length))});
    }
    auto released = lock.release();
    if (!released) return std::unexpected(released.error());
    return snapshot;
}

bool SharedRecord::valid() const noexcept {
    return impl_ && impl_->memory.valid() && impl_->mutex.valid();
}
std::size_t SharedRecord::capacity() const noexcept { return impl_ ? impl_->capacity : 0; }
void SharedRecord::close() noexcept { impl_.reset(); }

} // namespace cx::ipc
