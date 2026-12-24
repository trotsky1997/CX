#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "event.hpp"

#include <cstddef>
#include <map>
#include <span>
#include <string>
#include <vector>

namespace cx::logging {

enum class SourceLocationState { missing, invalid, valid };

struct SourceLocationKey {
    std::string file;
    std::uint_least32_t line = 0;

    [[nodiscard]] bool operator==(const SourceLocationKey&) const = default;
    [[nodiscard]] bool operator<(const SourceLocationKey& other) const noexcept {
        if (file != other.file) return file < other.file;
        return line < other.line;
    }
};

struct SourceLocationRow {
    Event event;
    SourceLocationState state = SourceLocationState::missing;
};

struct SourceLocationGroup {
    SourceLocationKey location;
    SourceLocationState state = SourceLocationState::missing;
    std::vector<std::size_t> row_indices;
};

// Owns copies of events in ingestion order. Group indices refer to rows(),
// preserving identity even when sequences are zero or repeated. Only the
// Source attached to each event is used for grouping.
class SourceLocationProjection {
    std::vector<SourceLocationRow> rows_;
    std::vector<SourceLocationGroup> groups_;
    std::map<SourceLocationKey, std::size_t> group_indices_;

public:
    [[nodiscard]] static SourceLocationState classify(const Source& source) noexcept;

    void ingest(const Event& event);
    void ingest(std::span<const Event> events);
    void clear() noexcept;

    [[nodiscard]] std::span<const SourceLocationRow> rows() const & noexcept { return rows_; }
    std::span<const SourceLocationRow> rows() const && = delete;
    [[nodiscard]] std::span<const SourceLocationGroup> groups() const & noexcept { return groups_; }
    std::span<const SourceLocationGroup> groups() const && = delete;
    [[nodiscard]] std::size_t size() const noexcept { return rows_.size(); }
};

} // namespace cx::logging
