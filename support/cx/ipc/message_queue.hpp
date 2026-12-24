// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "named_mutex.hpp"
#include "semaphore.hpp"
#include "shared_memory.hpp"

namespace cx::ipc {

enum class MessageQueueRole { producer, consumer };

// Bounded, local, same-user SPSC FIFO. Each instance owns a role lease.
// Use, move, close and destroy an instance on its acquiring thread.
// The creator owns the names and must remain alive while peers open them.
// A process exiting during an operation can strand a permit. Recreate the
// queue after such a failure. No crash recovery is provided.
class MessageQueue {
    struct Impl;
    std::unique_ptr<Impl> impl_;
    explicit MessageQueue(std::unique_ptr<Impl>);
public:
    MessageQueue();
    ~MessageQueue();
    MessageQueue(MessageQueue&&) noexcept;
    MessageQueue& operator=(MessageQueue&&) noexcept;
    MessageQueue(const MessageQueue&) = delete;
    MessageQueue& operator=(const MessageQueue&) = delete;

    // Both roles specify the same slot count and maximum payload size.
    // Names are logical local names accepted by the underlying IPC primitives.
    static Result<MessageQueue> create(std::string_view name, MessageQueueRole role,
                                       std::size_t slots, std::size_t max_payload);
    static Result<MessageQueue> open(std::string_view name, MessageQueueRole role,
                                     std::size_t slots, std::size_t max_payload);

    Result<void> send(::cx::Bytes payload, std::chrono::milliseconds timeout,
                      std::stop_token stop = {});
    // Returns an owning buffer. Empty messages are valid.
    Result<::cx::Buffer> receive(std::chrono::milliseconds timeout,
                                 std::stop_token stop = {});
    bool valid() const noexcept;
    void close() noexcept;
};

} // namespace cx::ipc
