// SPDX-License-Identifier: Apache-2.0
#include <cx/fs/watch_changes.hpp>

#include <algorithm>
#include <limits>
#include <utility>

namespace cx::fs {

std::vector<ChangeEvent> NativeChangeSource::poll(std::stop_token stop) {
    auto events = watches_.poll(stop);
    std::vector<ChangeEvent> result;
    result.reserve(events.size());
    for (auto &event : events) {
        ChangeKind kind = ChangeKind::overflow;
        switch (event.kind) {
        case WatchEventKind::created: kind = ChangeKind::created; break;
        case WatchEventKind::modified: kind = ChangeKind::modified; break;
        case WatchEventKind::removed: kind = ChangeKind::removed; break;
        case WatchEventKind::error: break;
        }
        result.push_back({kind, std::move(event.path), {}, std::move(event.error)});
    }
    return result;
}

ChangeConsumer::ChangeConsumer(std::unique_ptr<ChangeSource> source, std::size_t capacity)
    : source_(std::move(source)), capacity_(capacity) {}

void ChangeConsumer::require_rescan(std::optional<WatchError> error) {
    pending_.changes.clear();
    pending_.rescan_required = true;
    if (error && !pending_.error) pending_.error = std::move(error);
}

void ChangeConsumer::accept(ChangeEvent event) {
    if (event.kind == ChangeKind::overflow || event.error) {
        require_rescan(std::move(event.error));
        return;
    }
    if (event.path.empty() ||
        (event.kind == ChangeKind::renamed &&
         (!event.previous_path || event.previous_path->empty()))) {
        require_rescan();
        return;
    }
    if (version_ == std::numeric_limits<std::uint64_t>::max()) {
        require_rescan();
        return;
    }
    const auto version = ++version_;
    const Path &old_path = event.kind == ChangeKind::renamed ? *event.previous_path : event.path;
    auto &changes = pending_.changes;
    auto current = std::find_if(changes.begin(), changes.end(), [&](const PathChange &change) {
        return change.after && change.after->path == old_path;
    });

    // A rename into another pending endpoint cannot be resolved safely from
    // path-only events. Request a rescan rather than discard either history.
    if (event.kind == ChangeKind::renamed && !(old_path == event.path)) {
        const auto collision = std::find_if(changes.begin(), changes.end(), [&](const PathChange &change) {
            return change.after && change.after->path == event.path;
        });
        if (collision != changes.end()) {
            require_rescan();
            return;
        }
    }

    if (current != changes.end()) {
        if (event.kind == ChangeKind::removed) {
            if (!current->before) changes.erase(current);
            else current->after.reset();
        } else {
            current->after = VersionedPath{std::move(event.path), version};
            if (current->before && current->before->path == current->after->path &&
                event.kind == ChangeKind::renamed) {
                // A round trip still may have changed file metadata.
                current->before->version = std::min(current->before->version, version);
            }
        }
        return;
    }

    // A removal followed by creation at the same path becomes modification.
    if (event.kind == ChangeKind::created) {
        auto removed = std::find_if(changes.begin(), changes.end(), [&](const PathChange &change) {
            return !change.after && change.before && change.before->path == event.path;
        });
        if (removed != changes.end()) {
            removed->after = VersionedPath{std::move(event.path), version};
            return;
        }
    }
    if (changes.size() >= capacity_) {
        require_rescan();
        return;
    }
    PathChange change;
    if (event.kind != ChangeKind::created)
        change.before = VersionedPath{old_path, version};
    if (event.kind != ChangeKind::removed)
        change.after = VersionedPath{std::move(event.path), version};
    changes.push_back(std::move(change));
}

CollectStatus ChangeConsumer::collect(const async::Cancellation &cancel) {
    if (pending_.rescan_required) return CollectStatus::rescan_required;
    if (cancel.token.stop_requested()) return CollectStatus::cancelled;
    if (cancel.deadline.expired()) return CollectStatus::deadline;
    if (!source_) {
        require_rescan();
        return CollectStatus::rescan_required;
    }
    auto events = source_->poll(cancel.token.native_token());
    // A stopped native poll may return a partial set. Do not claim continuity.
    if (cancel.token.stop_requested()) {
        require_rescan();
        return CollectStatus::cancelled;
    }
    for (auto &event : events) {
        accept(std::move(event));
        if (pending_.rescan_required) return CollectStatus::rescan_required;
    }
    // The completed poll has been consumed even if the deadline elapsed.
    if (cancel.deadline.expired()) return CollectStatus::deadline;
    return CollectStatus::collected;
}

ChangeBatch ChangeConsumer::take() {
    ChangeBatch result;
    result.changes.swap(pending_.changes);
    result.rescan_required = pending_.rescan_required;
    result.error = pending_.error;
    return result;
}

void ChangeConsumer::acknowledge_rescan() {
    if (!pending_.rescan_required) return;
    pending_ = {};
    // Never reuse versions after exhaustion. A new consumer is required.
    if (version_ == std::numeric_limits<std::uint64_t>::max()) require_rescan();
}

} // namespace cx::fs
