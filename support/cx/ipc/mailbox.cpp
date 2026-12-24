// SPDX-License-Identifier: Apache-2.0
#include "mailbox.hpp"
#include <algorithm>
#include <limits>
#include <utility>

namespace cx::ipc {
namespace {
constexpr std::size_t header_size = 4;
// Both cooperating peers use binary permit ownership with the platform native maximum.
unsigned semaphore_max() noexcept { return NamedSemaphore::platform_maximum(); }

std::unexpected<Error> failure(ErrorCode code, const char* operation, const char* message) {
    return std::unexpected(Error{code,operation,message,0});
}

bool valid_parameters(std::string_view name, MailboxRole role, std::size_t capacity) {
    return !name.empty() && name.find('\0') == std::string_view::npos &&
           (role == MailboxRole::producer || role == MailboxRole::consumer) &&
           capacity > 0 && capacity <= std::numeric_limits<std::uint32_t>::max() &&
           capacity <= std::numeric_limits<std::size_t>::max() - header_size;
}

void write_length(::cx::MutableBytes bytes, std::uint32_t length) noexcept {
    for (unsigned i = 0; i < 4; ++i)
        bytes[i] = static_cast<std::byte>((length >> (8 * i)) & 0xffu);
}

std::uint32_t read_length(::cx::Bytes bytes) noexcept {
    std::uint32_t length = 0;
    for (unsigned i = 0; i < 4; ++i)
        length |= std::to_integer<std::uint32_t>(bytes[i]) << (8 * i);
    return length;
}

// Restore the acquired permit on exceptions and early exits until publication.
class Permit {
    NamedSemaphore* semaphore_;
public:
    explicit Permit(NamedSemaphore& semaphore) noexcept : semaphore_(&semaphore) {}
    Permit(const Permit&) = delete;
    Permit& operator=(const Permit&) = delete;
    ~Permit() { if (semaphore_) (void)semaphore_->post(); }
    void transfer() noexcept { semaphore_ = nullptr; }
};

Result<void> acquire(NamedSemaphore& semaphore, std::chrono::milliseconds timeout,
                     std::stop_token stop, const char* operation) {
    if (timeout.count() < 0)
        return failure(ErrorCode::limit, operation, "Negative timeout");
    auto result = semaphore.wait_for(timeout, stop);
    if (!result) return std::unexpected(result.error());
    if (!result.value()) return failure(ErrorCode::timeout, operation, "Timed out");
    return {};
}
} // namespace

struct Mailbox::Impl {
    SharedMemory memory;
    NamedSemaphore space;
    NamedSemaphore message;
    MailboxRole role;
    std::size_t capacity;

    Impl(SharedMemory m, NamedSemaphore s, NamedSemaphore q, MailboxRole r, std::size_t c)
        : memory(std::move(m)), space(std::move(s)), message(std::move(q)), role(r), capacity(c) {}
};

Mailbox::Mailbox() = default;
Mailbox::Mailbox(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
Mailbox::~Mailbox() = default;
Mailbox::Mailbox(Mailbox&&) noexcept = default;
Mailbox& Mailbox::operator=(Mailbox&&) noexcept = default;

Result<Mailbox> Mailbox::create(std::string_view name, MailboxRole role, std::size_t capacity) {
    if (!valid_parameters(name, role, capacity))
        return failure(ErrorCode::limit, "mailbox.create", "Invalid name, role or capacity");
    const std::string base(name);
    auto memory = SharedMemory::create(base + ".mem", header_size + capacity);
    if (!memory) return std::unexpected(memory.error());
    auto bytes = memory.value().writable_bytes();
    if (!bytes) return std::unexpected(bytes.error());
    write_length(bytes.value(), 0);
    auto space = NamedSemaphore::create(base + ".space", 1, semaphore_max());
    if (!space) return std::unexpected(space.error());
    auto message = NamedSemaphore::create(base + ".message", 0, semaphore_max());
    if (!message) return std::unexpected(message.error());
    return Mailbox(std::make_unique<Impl>(std::move(memory.value()), std::move(space.value()),
                                        std::move(message.value()), role, capacity));
}

Result<Mailbox> Mailbox::open(std::string_view name, MailboxRole role, std::size_t capacity) {
    if (!valid_parameters(name, role, capacity))
        return failure(ErrorCode::limit, "mailbox.open", "Invalid name, role or capacity");
    const std::string base(name);
    auto memory = SharedMemory::open(base + ".mem", header_size + capacity,
        role == MailboxRole::producer ? MappingAccess::read_write : MappingAccess::read_only);
    if (!memory) return std::unexpected(memory.error());
    auto space = NamedSemaphore::open(base + ".space", semaphore_max());
    if (!space) return std::unexpected(space.error());
    auto message = NamedSemaphore::open(base + ".message", semaphore_max());
    if (!message) return std::unexpected(message.error());
    return Mailbox(std::make_unique<Impl>(std::move(memory.value()), std::move(space.value()),
                                        std::move(message.value()), role, capacity));
}

Result<void> Mailbox::send(::cx::Bytes payload, std::chrono::milliseconds timeout,
                           std::stop_token stop) {
    if (!valid()) return failure(ErrorCode::closed, "mailbox.send", "Mailbox closed");
    if (impl_->role != MailboxRole::producer)
        return failure(ErrorCode::permission, "mailbox.send", "Producer role required");
    if (payload.size() > impl_->capacity)
        return failure(ErrorCode::limit, "mailbox.send", "Payload exceeds capacity");
    auto bytes = impl_->memory.writable_bytes();
    if (!bytes) return std::unexpected(bytes.error());
    auto acquired = acquire(impl_->space, timeout, stop, "mailbox.send");
    if (!acquired) return std::unexpected(acquired.error());
    Permit permit(impl_->space);
    auto destination = bytes.value();
    if (!payload.empty())
        std::copy(payload.begin(), payload.end(), destination.begin() + header_size);
    write_length(destination, static_cast<std::uint32_t>(payload.size()));
    auto posted = impl_->message.post();
    if (!posted) return std::unexpected(posted.error());
    permit.transfer();
    return {};
}

Result<::cx::Buffer> Mailbox::receive(std::chrono::milliseconds timeout, std::stop_token stop) {
    if (!valid()) return failure(ErrorCode::closed, "mailbox.receive", "Mailbox closed");
    if (impl_->role != MailboxRole::consumer)
        return failure(ErrorCode::permission, "mailbox.receive", "Consumer role required");
    auto acquired = acquire(impl_->message, timeout, stop, "mailbox.receive");
    if (!acquired) return std::unexpected(acquired.error());
    // Once acquired, discard the slot on every exit, including allocation failure.
    Permit permit(impl_->space);
    auto bytes = impl_->memory.bytes();
    const auto length = read_length(bytes);
    if (length > impl_->capacity) {
        auto posted = impl_->space.post();
        permit.transfer();
        if (!posted) return std::unexpected(posted.error());
        return failure(ErrorCode::invalid_frame, "mailbox.receive", "Invalid payload length");
    }
    auto copy = ::cx::Buffer::copy(bytes.subspan(header_size, length));
    auto posted = impl_->space.post();
    permit.transfer();
    if (!posted) return std::unexpected(posted.error());
    return copy;
}

bool Mailbox::valid() const noexcept {
    return impl_ && impl_->memory.valid() && impl_->space.valid() && impl_->message.valid();
}
std::size_t Mailbox::capacity() const noexcept { return impl_ ? impl_->capacity : 0; }
void Mailbox::close() noexcept { impl_.reset(); }

} // namespace cx::ipc
