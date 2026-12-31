// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "document.hpp"
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <vector>

namespace cx::editor {

// Own one cache per Session. All limits count integers in the LSP data array,
// including the five integers in each encoded token record.
struct SemanticDeltaLimits {
    std::size_t max_results = 32;
    std::size_t max_result_integers = 250000;
    std::size_t max_cached_integers = 1000000;
};

class SemanticDeltaCache {
public:
    explicit SemanticDeltaCache(SemanticDeltaLimits limits = {});

    // data is the already relative-encoded LSP semantic token array.
    // Invalid arrays throw std::invalid_argument. Results exceeding the cache
    // limits are returned in full without a resultId.
    Json full(const string& uri, std::int64_t version, std::uint64_t snapshot,
              const Json& data);
    Json delta(const string& uri, std::int64_t version, std::uint64_t snapshot,
               const string& previous_result_id, const Json& data);

    // Clearing does not reuse previously issued IDs.
    void clear();
    void erase(const string& uri);
    std::size_t size() const noexcept { return entries_.size(); }
    std::size_t cached_integers() const noexcept { return cached_integers_; }

private:
    using Data = std::vector<std::uint32_t>;
    struct Entry {
        string uri;
        std::int64_t version;
        std::uint64_t snapshot;
        string result_id;
        Data data;
    };

    SemanticDeltaLimits limits_;
    std::deque<Entry> entries_;
    std::size_t cached_integers_ = 0;
    std::uint64_t next_id_ = 1;

    Json update(const string& uri, std::int64_t version, std::uint64_t snapshot,
                const std::optional<string>& previous_result_id, const Json& data);
    const Entry* find_id(const string& uri, const string& id) const;
    const Entry* find_current(const string& uri, std::int64_t version,
                              std::uint64_t snapshot, const Data& data) const;
    string insert(const string& uri, std::int64_t version, std::uint64_t snapshot, Data data);
};

} // namespace cx::editor
