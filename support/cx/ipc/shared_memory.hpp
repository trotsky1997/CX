// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "endpoint.hpp"

namespace cx::ipc {

enum class MappingAccess { read_only, read_write };
struct SharedMemoryOptions {
    std::size_t maximum_bytes = 256u * 1024u * 1024u;
};

// Named shared memory between consenting local applications. The creating owner
// is responsible for name removal; opened views retain independent OS handles.
class SharedMemory {
    struct Impl;
    std::unique_ptr<Impl> impl_;
    explicit SharedMemory(std::unique_ptr<Impl> impl);
public:
    SharedMemory();
    ~SharedMemory();
    SharedMemory(SharedMemory&&) noexcept;
    SharedMemory& operator=(SharedMemory&&) noexcept;
    SharedMemory(const SharedMemory&) = delete;
    SharedMemory& operator=(const SharedMemory&) = delete;
    static Result<SharedMemory> create(std::string_view logical_name, std::size_t size,
                                       SharedMemoryOptions = {});
    static Result<SharedMemory> open(std::string_view logical_name, std::size_t size,
                                     MappingAccess access, SharedMemoryOptions = {});
    bool valid() const noexcept;
    std::size_t size() const noexcept;
    MappingAccess access() const noexcept;
    ::cx::Bytes bytes() const & noexcept;
    ::cx::Bytes bytes() const && = delete;
    Result<::cx::MutableBytes> writable_bytes() &;
    Result<::cx::MutableBytes> writable_bytes() && = delete;
    void close() noexcept;
};

} // namespace cx::ipc
