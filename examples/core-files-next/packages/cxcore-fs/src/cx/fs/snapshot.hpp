#pragma once
// SPDX-License-Identifier: Apache-2.0
#ifndef CX_FS_BUILDING_MODULE
#include <cx/core/buffer.hpp>
#include <cx/core/memory_stream.hpp>
#include <cx/fs/ref.hpp>

#include <cstddef>
#include <utility>
#endif

namespace cx::fs {

// Read-only owning replay of the bytes captured by snapshot(). Any Bytes span
// or SpanReader borrows this object and is invalidated by its destruction,
// move construction, or move assignment.
class Snapshot {
    Buffer content_;

    explicit Snapshot(Buffer content) noexcept : content_(std::move(content)) {}

    friend Result<Snapshot, ContentError> snapshot(const FileRef &, io::ReadOptions);

  public:
    Snapshot() = delete;
    Snapshot(const Snapshot &) = delete;
    Snapshot &operator=(const Snapshot &) = delete;
    Snapshot(Snapshot &&) noexcept = default;
    Snapshot &operator=(Snapshot &&) noexcept = default;

    [[nodiscard]] std::size_t size() const noexcept { return content_.size(); }

    [[nodiscard]] bool empty() const noexcept { return content_.empty(); }

    [[nodiscard]] Bytes bytes() const & noexcept { return content_.bytes(); }
    void bytes() && = delete;
    void bytes() const && = delete;

    // Each call creates an independent reader positioned at byte zero.
    [[nodiscard]] io::SpanReader reader() const & noexcept {
        return io::SpanReader(content_.bytes());
    }
    void reader() && = delete;
    void reader() const && = delete;
};

// Captures bounded in-memory bytes through FileRef. Replay guarantees apply to
// the captured sequence only, not to source consistency during the read.
[[nodiscard]] inline Result<Snapshot, ContentError>
snapshot(const FileRef &source, io::ReadOptions options = {}) {
    auto captured = source.bytes(options);
    if (!captured)
        return std::unexpected(std::move(captured.error()));
    return Snapshot(std::move(*captured));
}

} // namespace cx::fs
