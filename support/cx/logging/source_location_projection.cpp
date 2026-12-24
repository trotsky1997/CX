// SPDX-License-Identifier: Apache-2.0
#include "source_location_projection.hpp"

#include <utility>

namespace cx::logging {

SourceLocationState SourceLocationProjection::classify(const Source& source) noexcept {
    if (source.file.empty() && source.function.empty() && source.line == 0 && source.column == 0)
        return SourceLocationState::missing;
    if (source.file.empty() || source.line == 0)
        return SourceLocationState::invalid;
    return SourceLocationState::valid;
}

void SourceLocationProjection::ingest(const Event& event) {
    SourceLocationRow row{event, classify(event.source)};
    SourceLocationKey key{row.event.source.file, row.event.source.line};
    auto found = group_indices_.find(key);
    const auto row_index = rows_.size();
    if (found != group_indices_.end()) {
        auto& indices = groups_[found->second].row_indices;
        indices.push_back(row_index);
        try {
            rows_.push_back(std::move(row));
        } catch (...) {
            indices.pop_back();
            throw;
        }
        return;
    }

    SourceLocationGroup group{key, row.state, {row_index}};
    const auto group_index = groups_.size();
    auto inserted = group_indices_.emplace(std::move(key), group_index).first;
    try {
        groups_.push_back(std::move(group));
        try {
            rows_.push_back(std::move(row));
        } catch (...) {
            groups_.pop_back();
            throw;
        }
    } catch (...) {
        group_indices_.erase(inserted);
        throw;
    }
}

void SourceLocationProjection::ingest(std::span<const Event> events) {
    for (const auto& event : events) ingest(event);
}

void SourceLocationProjection::clear() noexcept {
    group_indices_.clear();
    groups_.clear();
    rows_.clear();
}

} // namespace cx::logging
