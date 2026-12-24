// SPDX-License-Identifier: Apache-2.0
#include <cx/fs/watch.hpp>

#include <algorithm>

namespace cx::fs {
namespace {
[[nodiscard]] WatchError native_error(std::error_code ec, WatchOperation op) noexcept {
    return WatchError{WatchErrorCode::native_error, op, ec};
}
}

std::expected<WatchSet::Snapshot, WatchError> WatchSet::observe(const Path &path,
                                                                WatchOperation operation) {
    std::error_code ec;
    const auto status = std::filesystem::symlink_status(path.native(), ec);
    if (ec) {
        if (ec == std::errc::no_such_file_or_directory)
            return std::unexpected(WatchError{WatchErrorCode::status_unknown, operation, ec});
        return std::unexpected(native_error(ec, operation));
    }
    if (status.type() == std::filesystem::file_type::not_found ||
        status.type() == std::filesystem::file_type::none)
        return std::unexpected(WatchError{WatchErrorCode::status_unknown, operation});
    if (status.type() == std::filesystem::file_type::symlink)
        return std::unexpected(WatchError{WatchErrorCode::is_symlink, operation});
    if (status.type() == std::filesystem::file_type::directory)
        return std::unexpected(WatchError{WatchErrorCode::is_directory, operation});

    std::uintmax_t size = 0;
    if (status.type() == std::filesystem::file_type::regular) {
        size = std::filesystem::file_size(path.native(), ec);
        if (ec) return std::unexpected(native_error(ec, operation));
    }
    const auto time = std::filesystem::last_write_time(path.native(), ec);
    if (ec) return std::unexpected(native_error(ec, operation));
    return Snapshot{status.type(), size, time};
}

std::expected<void, WatchError> WatchSet::add(const Path &path) {
    if (path.empty())
        return std::unexpected(WatchError{WatchErrorCode::invalid_path, WatchOperation::add});
    const auto found = std::lower_bound(entries_.begin(), entries_.end(), path,
        [](const Entry &entry, const Path &key) { return entry.path.native() < key.native(); });
    if (found != entries_.end() && found->path == path) return {};
    if (entries_.size() >= options_.max_entries)
        return std::unexpected(WatchError{WatchErrorCode::entry_limit, WatchOperation::add});
    auto snapshot = observe(path, WatchOperation::add);
    if (!snapshot) return std::unexpected(snapshot.error());
    entries_.insert(found, Entry{path, *snapshot});
    return {};
}

std::expected<bool, WatchError> WatchSet::remove(const Path &path) {
    const auto found = std::lower_bound(entries_.begin(), entries_.end(), path,
        [](const Entry &entry, const Path &key) { return entry.path.native() < key.native(); });
    if (found == entries_.end() || !(found->path == path)) return false;
    entries_.erase(found);
    return true;
}

std::vector<WatchEvent> WatchSet::poll(std::stop_token stop) {
    std::vector<WatchEvent> events;
    events.reserve(entries_.size());
    for (auto &entry : entries_) {
        if (stop.stop_requested()) break;
        auto current = observe(entry.path, WatchOperation::poll);
        if (!current) {
            const auto &error = current.error();
            if (error.native_error() == std::errc::no_such_file_or_directory) {
                events.push_back(WatchEvent{entry.path, WatchEventKind::removed, std::nullopt});
                // Preserve the prior snapshot so a later reappearance is a create.
            } else {
                events.push_back(WatchEvent{entry.path, WatchEventKind::error, error});
            }
            continue;
        }
        if (current->type != entry.snapshot.type || current->size != entry.snapshot.size ||
            current->modified != entry.snapshot.modified) {
            const bool was_missing = false;
            (void)was_missing;
            events.push_back(WatchEvent{entry.path, WatchEventKind::modified, std::nullopt});
            entry.snapshot = *current;
        }
    }
    return events;
}

} // namespace cx::fs
