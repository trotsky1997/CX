// SPDX-License-Identifier: Apache-2.0
#include "message_queue.hpp"
#include <algorithm>
#include <limits>
#include <new>
#include <type_traits>
#include <utility>

namespace cx::ipc {
namespace {
// Wire format, all integers unsigned little-endian, with no native padding.
// Header: magic u32, version u32, slots u32, max_payload u32,
//         next_write u32, next_read u32.
// Each slot: length u32 followed by max_payload bytes.
constexpr std::size_t header_size = 24;
constexpr std::size_t length_size = 4;
constexpr std::uint32_t magic = 0x31514d43u;
constexpr std::uint32_t version = 1;
constexpr std::size_t write_index = 16;
constexpr std::size_t read_index = 20;

std::unexpected<Error> fail(ErrorCode code, const char* operation, const char* message) {
    return std::unexpected(Error{code, operation, message, 0});
}

std::uint32_t load32(::cx::Bytes bytes, std::size_t offset) noexcept {
    std::uint32_t value = 0;
    for (unsigned i = 0; i != 4; ++i)
        value |= std::to_integer<std::uint32_t>(bytes[offset + i]) << (8 * i);
    return value;
}

void store32(::cx::MutableBytes bytes, std::size_t offset, std::uint32_t value) noexcept {
    for (unsigned i = 0; i != 4; ++i)
        bytes[offset + i] = static_cast<std::byte>((value >> (8 * i)) & 0xffu);
}

Result<std::size_t> mapping_size(std::string_view name, MessageQueueRole role,
                                 std::size_t slots, std::size_t payload) {
    constexpr auto u32max = std::numeric_limits<std::uint32_t>::max();
    constexpr auto size_max = std::numeric_limits<std::size_t>::max();
    if (name.empty() || name.find('\0') != std::string_view::npos ||
        (role != MessageQueueRole::producer && role != MessageQueueRole::consumer) ||
        slots == 0 || slots > u32max || slots > NamedSemaphore::platform_maximum() ||
        payload > u32max || payload > size_max - length_size)
        return fail(ErrorCode::limit, "queue.layout", "Invalid name, role or dimensions");
    const auto stride = length_size + payload;
    if (slots > (size_max - header_size) / stride)
        return fail(ErrorCode::limit, "queue.layout", "Mapping size overflow");
    const auto size = header_size + slots * stride;
    if (size > SharedMemoryOptions{}.maximum_bytes)
        return fail(ErrorCode::limit, "queue.layout", "Mapping exceeds shared memory limit");
    return size;
}

// Owns a reserved permit until it is restored or transferred to the peer.
class Reservation {
    NamedSemaphore* semaphore_;
public:
    explicit Reservation(NamedSemaphore& semaphore) noexcept : semaphore_(&semaphore) {}
    Reservation(const Reservation&) = delete;
    Reservation& operator=(const Reservation&) = delete;
    ~Reservation() { if (semaphore_) (void)semaphore_->post(); }
    Result<void> restore() {
        auto* semaphore = std::exchange(semaphore_, nullptr);
        return semaphore->post();
    }
    void transfer() noexcept { semaphore_ = nullptr; }
};

Result<void> acquire(NamedSemaphore& semaphore, std::chrono::milliseconds timeout,
                     std::stop_token stop, const char* operation) {
    if (timeout.count() < 0)
        return fail(ErrorCode::limit, operation, "Negative timeout");
    if (stop.stop_requested())
        return fail(ErrorCode::interrupted, operation, "Cancelled");
    auto result = semaphore.wait_for(timeout, stop);
    if (!result) return std::unexpected(result.error());
    if (!*result) return fail(ErrorCode::timeout, operation, "Timed out");
    return {};
}

Result<void> take_role(NamedMutex& mutex) {
    auto lock = mutex.lock_for(std::chrono::milliseconds{0});
    if (!lock) return std::unexpected(lock.error());
    if (*lock == MutexAcquire::timeout)
        return fail(ErrorCode::would_block, "queue.role", "Role already occupied");
    if (*lock == MutexAcquire::acquired_after_owner_exit) {
        auto released = mutex.unlock();
        if (!released) return std::unexpected(released.error());
        return fail(ErrorCode::invalid_frame, "queue.role", "Role owner exited; recreate queue");
    }
    return {};
}

template<class T>
Result<::cx::Buffer> as_buffer_result(T&& value) {
    if constexpr (std::is_same_v<std::remove_cvref_t<T>, ::cx::Buffer>) {
        return std::forward<T>(value);
    } else {
        if (!value) return fail(ErrorCode::system, "queue.receive", "Buffer allocation failed");
        return std::move(*value);
    }
}
} // namespace

struct MessageQueue::Impl {
    // Destruction releases the lease before closing the other resources.
    SharedMemory memory;
    NamedSemaphore spaces;
    NamedSemaphore messages;
    NamedMutex other_role;
    NamedMutex lease;
    MessageQueueRole role;
    std::size_t slots;
    std::size_t payload;
    bool usable = true;

    Impl(SharedMemory m, NamedSemaphore s, NamedSemaphore q, NamedMutex other,
         NamedMutex own, MessageQueueRole r, std::size_t n, std::size_t p)
        : memory(std::move(m)), spaces(std::move(s)), messages(std::move(q)),
          other_role(std::move(other)), lease(std::move(own)), role(r), slots(n), payload(p) {}

    ~Impl() {
        if (lease.owns_lock()) (void)lease.unlock();
    }

    std::size_t slot_offset(std::uint32_t index) const noexcept {
        return header_size + static_cast<std::size_t>(index) * (length_size + payload);
    }
    std::uint32_t next(std::uint32_t index) const noexcept {
        return static_cast<std::size_t>(index) + 1 == slots ? 0 : index + 1;
    }
};

MessageQueue::MessageQueue() = default;
MessageQueue::MessageQueue(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
MessageQueue::~MessageQueue() = default;
MessageQueue::MessageQueue(MessageQueue&&) noexcept = default;
MessageQueue& MessageQueue::operator=(MessageQueue&&) noexcept = default;

Result<MessageQueue> MessageQueue::create(std::string_view name, MessageQueueRole role,
                                           std::size_t slots, std::size_t max_payload) try {
    auto size = mapping_size(name, role, slots, max_payload);
    if (!size) return std::unexpected(size.error());
    const std::string base(name);
    auto memory = SharedMemory::create(base + ".mem", *size);
    if (!memory) return std::unexpected(memory.error());
    auto bytes = memory->writable_bytes();
    if (!bytes) return std::unexpected(bytes.error());
    store32(*bytes, 0, magic);
    store32(*bytes, 4, version);
    store32(*bytes, 8, static_cast<std::uint32_t>(slots));
    store32(*bytes, 12, static_cast<std::uint32_t>(max_payload));
    store32(*bytes, write_index, 0);
    store32(*bytes, read_index, 0);
    auto producer = NamedMutex::create(base + ".producer");
    if (!producer) return std::unexpected(producer.error());
    auto consumer = NamedMutex::create(base + ".consumer");
    if (!consumer) return std::unexpected(consumer.error());
    auto spaces = NamedSemaphore::create(base + ".spaces", static_cast<unsigned>(slots),
                                         NamedSemaphore::platform_maximum());
    if (!spaces) return std::unexpected(spaces.error());
    // Creation of the final semaphore makes the initialized queue available.
    auto messages = NamedSemaphore::create(base + ".messages", 0, NamedSemaphore::platform_maximum());
    if (!messages) return std::unexpected(messages.error());
    auto& own = role == MessageQueueRole::producer ? *producer : *consumer;
    auto locked = take_role(own);
    if (!locked) return std::unexpected(locked.error());
    auto impl = std::make_unique<Impl>(std::move(*memory), std::move(*spaces), std::move(*messages),
        std::move(role == MessageQueueRole::producer ? *consumer : *producer), std::move(own),
        role, slots, max_payload);
    return MessageQueue(std::move(impl));
} catch (const std::bad_alloc&) {
    return fail(ErrorCode::system, "queue.create", "Allocation failed");
}

Result<MessageQueue> MessageQueue::open(std::string_view name, MessageQueueRole role,
                                         std::size_t slots, std::size_t max_payload) try {
    auto size = mapping_size(name, role, slots, max_payload);
    if (!size) return std::unexpected(size.error());
    const std::string base(name);
    // Require the final creation step to have completed before reading the header.
    auto messages = NamedSemaphore::open(base + ".messages", NamedSemaphore::platform_maximum());
    if (!messages) return std::unexpected(messages.error());
    auto memory = SharedMemory::open(base + ".mem", *size, MappingAccess::read_write);
    if (!memory) return std::unexpected(memory.error());
    const auto bytes = memory->bytes();
    if (load32(bytes, 0) != magic || load32(bytes, 4) != version ||
        load32(bytes, 8) != slots || load32(bytes, 12) != max_payload)
        return fail(ErrorCode::invalid_frame, "queue.open", "Queue layout mismatch");
    auto spaces = NamedSemaphore::open(base + ".spaces", NamedSemaphore::platform_maximum());
    if (!spaces) return std::unexpected(spaces.error());
    auto own = NamedMutex::open(base + (role == MessageQueueRole::producer ? ".producer" : ".consumer"));
    if (!own) return std::unexpected(own.error());
    auto locked = take_role(*own);
    if (!locked) return std::unexpected(locked.error());
    auto impl = std::make_unique<Impl>(std::move(*memory), std::move(*spaces), std::move(*messages),
        NamedMutex{}, std::move(*own), role, slots, max_payload);
    return MessageQueue(std::move(impl));
} catch (const std::bad_alloc&) {
    return fail(ErrorCode::system, "queue.open", "Allocation failed");
}

Result<void> MessageQueue::send(::cx::Bytes payload, std::chrono::milliseconds timeout,
                                 std::stop_token stop) {
    if (!valid()) return fail(ErrorCode::closed, "queue.send", "Queue closed or unusable");
    auto& q = *impl_;
    if (q.role != MessageQueueRole::producer)
        return fail(ErrorCode::permission, "queue.send", "Producer role required");
    if (payload.size() > q.payload)
        return fail(ErrorCode::limit, "queue.send", "Payload exceeds slot size");
    auto writable = q.memory.writable_bytes();
    if (!writable) return std::unexpected(writable.error());
    auto acquired = acquire(q.spaces, timeout, stop, "queue.send");
    if (!acquired) return acquired;
    Reservation permit(q.spaces);
    auto bytes = *writable;
    const auto index = load32(bytes, write_index);
    if (index >= q.slots) {
        auto restored = permit.restore();
        q.usable = false;
        if (!restored) return restored;
        return fail(ErrorCode::invalid_frame, "queue.send", "Invalid write index");
    }
    const auto offset = q.slot_offset(index);
    if (!payload.empty())
        std::copy(payload.begin(), payload.end(), bytes.begin() + offset + length_size);
    store32(bytes, offset, static_cast<std::uint32_t>(payload.size()));
    if (stop.stop_requested()) {
        auto restored = permit.restore();
        if (!restored) { q.usable = false; return restored; }
        return fail(ErrorCode::interrupted, "queue.send", "Cancelled");
    }
    // Only this role accesses its index. Roll back if publication fails.
    store32(bytes, write_index, q.next(index));
    auto posted = q.messages.post();
    if (!posted) {
        store32(bytes, write_index, index);
        auto restored = permit.restore();
        q.usable = false;
        if (!restored) return restored;
        return posted;
    }
    permit.transfer();
    return {};
}

Result<::cx::Buffer> MessageQueue::receive(std::chrono::milliseconds timeout, std::stop_token stop) {
    if (!valid()) return fail(ErrorCode::closed, "queue.receive", "Queue closed or unusable");
    auto& q = *impl_;
    if (q.role != MessageQueueRole::consumer)
        return fail(ErrorCode::permission, "queue.receive", "Consumer role required");
    auto writable = q.memory.writable_bytes();
    if (!writable) return std::unexpected(writable.error());
    auto acquired = acquire(q.messages, timeout, stop, "queue.receive");
    if (!acquired) return std::unexpected(acquired.error());
    Reservation permit(q.messages);
    auto bytes = *writable;
    const auto index = load32(bytes, read_index);
    if (index >= q.slots) {
        auto restored = permit.restore();
        q.usable = false;
        if (!restored) return std::unexpected(restored.error());
        return fail(ErrorCode::invalid_frame, "queue.receive", "Invalid read index");
    }
    const auto offset = q.slot_offset(index);
    const auto length = load32(bytes, offset);
    if (length > q.payload) {
        auto restored = permit.restore();
        q.usable = false;
        if (!restored) return std::unexpected(restored.error());
        return fail(ErrorCode::invalid_frame, "queue.receive", "Invalid slot length");
    }
    try {
        auto copy = as_buffer_result(::cx::Buffer::copy(bytes.subspan(offset + length_size, length)));
        if (!copy || stop.stop_requested()) {
            auto restored = permit.restore();
            if (!restored) { q.usable = false; return std::unexpected(restored.error()); }
            if (!copy) return std::unexpected(copy.error());
            return fail(ErrorCode::interrupted, "queue.receive", "Cancelled");
        }
        store32(bytes, read_index, q.next(index));
        auto posted = q.spaces.post();
        if (!posted) {
            store32(bytes, read_index, index);
            auto restored = permit.restore();
            q.usable = false;
            if (!restored) return std::unexpected(restored.error());
            return std::unexpected(posted.error());
        }
        permit.transfer();
        return copy;
    } catch (const std::bad_alloc&) {
        auto restored = permit.restore();
        if (!restored) { q.usable = false; return std::unexpected(restored.error()); }
        return fail(ErrorCode::system, "queue.receive", "Allocation failed");
    }
}

bool MessageQueue::valid() const noexcept {
    return impl_ && impl_->usable && impl_->memory.valid() && impl_->spaces.valid() &&
           impl_->messages.valid() && impl_->lease.valid() && impl_->lease.owns_lock();
}
void MessageQueue::close() noexcept { impl_.reset(); }

} // namespace cx::ipc
