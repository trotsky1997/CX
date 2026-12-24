// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "semaphore.hpp"
#include "shared_memory.hpp"

namespace cx::ipc {

enum class MailboxRole { producer, consumer };

// One producer and one consumer, each confined to one owning thread.
// Both peers must agree on the name and capacity. The creator owns the names.
// Operations provide no recovery if a process exits while holding a permit.
class Mailbox {
    struct Impl;
    std::unique_ptr<Impl> impl_;
    explicit Mailbox(std::unique_ptr<Impl>);
public:
    Mailbox();
    ~Mailbox();
    Mailbox(Mailbox&&) noexcept;
    Mailbox& operator=(Mailbox&&) noexcept;
    Mailbox(const Mailbox&) = delete;
    Mailbox& operator=(const Mailbox&) = delete;

    // Capacity is the maximum payload size in bytes, excluding the header.
    static Result<Mailbox> create(std::string_view name, MailboxRole role,
                                  std::size_t capacity);
    static Result<Mailbox> open(std::string_view name, MailboxRole role,
                                std::size_t capacity);

    Result<void> send(::cx::Bytes payload, std::chrono::milliseconds timeout,
                      std::stop_token stop = {});
    // Returns an owning copy. An empty message is valid.
    Result<::cx::Buffer> receive(std::chrono::milliseconds timeout,
                                 std::stop_token stop = {});
    bool valid() const noexcept;
    std::size_t capacity() const noexcept;
    void close() noexcept;
};

} // namespace cx::ipc
