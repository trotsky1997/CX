// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "endpoint.hpp"
#include <chrono>
#include <cstdint>
#include <optional>
#include <stop_token>

namespace cx::ipc {

struct SharedRecordSnapshot {
    std::uint64_t generation;
    ::cx::Buffer payload;
};

// Latest-value messages for cooperating applications running as the same user.
// All participants must agree on the logical name and payload capacity.
// The creator owns the names. Opened instances retain their own OS handles.
// Operations serialize access with a named mutex. No crash recovery is provided.
// An instance must not be closed, moved or destroyed during an operation.
class SharedRecord {
    struct Impl;
    std::unique_ptr<Impl> impl_;
    explicit SharedRecord(std::unique_ptr<Impl>);
public:
    SharedRecord();
    ~SharedRecord();
    SharedRecord(SharedRecord&&) noexcept;
    SharedRecord& operator=(SharedRecord&&) noexcept;
    SharedRecord(const SharedRecord&) = delete;
    SharedRecord& operator=(const SharedRecord&) = delete;

    // Capacity is the maximum payload size in bytes, excluding the header.
    // The named resources use the suffixes .record.mem and .record.mutex.
    static Result<SharedRecord> create(std::string_view name, std::size_t capacity);
    static Result<SharedRecord> open(std::string_view name, std::size_t capacity,
                                    std::chrono::milliseconds timeout = std::chrono::milliseconds{1000},
                                    std::stop_token stop = {});

    // Replaces the previous value and advances the generation. Empty is valid.
    Result<void> publish(::cx::Bytes payload, std::chrono::milliseconds timeout,
                         std::stop_token stop = {});
    // Returns no value before the first publish. The snapshot owns its bytes.
    Result<std::optional<SharedRecordSnapshot>> read(std::chrono::milliseconds timeout,
                                                    std::stop_token stop = {});
    bool valid() const noexcept;
    std::size_t capacity() const noexcept;
    void close() noexcept;
};

} // namespace cx::ipc
