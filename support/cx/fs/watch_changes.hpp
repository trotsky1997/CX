#pragma once
// SPDX-License-Identifier: Apache-2.0
#ifndef CX_FS_BUILDING_MODULE
#include <cx/async/cancel.hpp>
#include <cx/fs/watch.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <stop_token>
#include <vector>
#endif

namespace cx::fs {

// Rename requires an explicit source-provided pair. WatchSet itself reports
// creation and removal separately and provides no file identity.
enum class ChangeKind { created, modified, removed, renamed, overflow };

struct ChangeEvent {
    ChangeKind kind;
    Path path;                         // New path for a rename.
    std::optional<Path> previous_path;  // Old path for a rename.
    std::optional<WatchError> error;
};

// A synchronous source. poll transfers ownership of all returned events.
class ChangeSource {
  public:
    virtual ~ChangeSource() = default;
    [[nodiscard]] virtual std::vector<ChangeEvent> poll(std::stop_token stop) = 0;
};

// Owns the explicitly registered native watch set.
class NativeChangeSource final : public ChangeSource {
    WatchSet watches_;

  public:
    explicit NativeChangeSource(WatchSet watches) : watches_(std::move(watches)) {}
    [[nodiscard]] std::vector<ChangeEvent> poll(std::stop_token stop) override;
};

// Versions identify observations within one consumer's lifetime. A before
// version identifies the observation that first established the old path.
struct VersionedPath {
    Path path;
    std::uint64_t version;
};

// A missing endpoint denotes creation or removal. Different endpoint paths
// denote a rename, and equal paths denote modification.
struct PathChange {
    std::optional<VersionedPath> before;
    std::optional<VersionedPath> after;
};

struct ChangeBatch {
    std::vector<PathChange> changes;
    bool rescan_required = false;
    std::optional<WatchError> error;
};

enum class CollectStatus { collected, cancelled, deadline, rescan_required };

// Single-threaded consumer. Owns its source and pending changes. No directory
// enumeration or content reads are performed. Capacity bounds pending changes.
class ChangeConsumer {
    std::unique_ptr<ChangeSource> source_;
    std::size_t capacity_;
    std::uint64_t version_ = 0;
    ChangeBatch pending_;

    void require_rescan(std::optional<WatchError> error = {});
    void accept(ChangeEvent event);

  public:
    // A null source is treated as an observation failure requiring rescan.
    explicit ChangeConsumer(std::unique_ptr<ChangeSource> source,
                            std::size_t capacity = 4096);
    ChangeConsumer(const ChangeConsumer &) = delete;
    ChangeConsumer &operator=(const ChangeConsumer &) = delete;
    ChangeConsumer(ChangeConsumer &&) noexcept = default;
    ChangeConsumer &operator=(ChangeConsumer &&) noexcept = default;

    // Poll once. Cancellation and deadline checks are cooperative. If a poll
    // is interrupted, the source may have omitted observations, so rescan is
    // required. A deadline cannot interrupt a blocking source on its own.
    [[nodiscard]] CollectStatus collect(const async::Cancellation &cancel = {});

    // Transfers pending changes. A rescan requirement remains latched until
    // acknowledge_rescan() is called after the caller restores its state.
    [[nodiscard]] ChangeBatch take();
    void acknowledge_rescan();
};

} // namespace cx::fs
