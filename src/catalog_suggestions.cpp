// SPDX-License-Identifier: Apache-2.0
#include "catalog_suggestions.hpp"

#include <algorithm>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace cx::upstream_native {
namespace {

std::string fold_ascii(std::string value) {
    for (char& c : value) {
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c + ('a' - 'A'));
    }
    return value;
}

std::string make_label(const CatalogSuggestionRecord& record) {
    return record.name + " [" + record.provider + " / " + record.registry +
           " / " + record.native_id + "]";
}

std::string required_string(const Json& object, const char* field) {
    if (!object.is_object() || !object.contains(field) || !object.at(field).is_string())
        throw std::invalid_argument(std::string("Expected string field: ") + field);
    return object.at(field).get<std::string>();
}

bool starts_with(const std::string& value, const std::string& prefix) {
    return value.compare(0, prefix.size(), prefix) == 0;
}

} // namespace

CatalogSuggestions::CatalogSuggestions(const std::vector<CatalogSuggestionRecord>& records) {
    auto sorted = records;
    // Sort before deduplication so conflicting display names for one identity
    // resolve consistently regardless of input order.
    std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) {
        return std::tie(a.provider, a.registry, a.native_id, a.name) <
               std::tie(b.provider, b.registry, b.native_id, b.name);
    });
    entries_.reserve(sorted.size());
    for (const auto& record : sorted) {
        if (!entries_.empty()) {
            const auto& last = entries_.back().suggestion.record;
            if (std::tie(last.provider, last.registry, last.native_id) ==
                std::tie(record.provider, record.registry, record.native_id))
                continue;
        }
        entries_.push_back({{record, make_label(record)}, fold_ascii(record.name),
                            fold_ascii(record.native_id), fold_ascii(record.provider),
                            fold_ascii(record.registry)});
    }
}

CatalogSuggestions CatalogSuggestions::from_records(const Json& records) {
    if (!records.is_array())
        throw std::invalid_argument("Expected an array of normalized catalog records");
    std::vector<CatalogSuggestionRecord> normalized;
    normalized.reserve(records.size());
    for (const auto& record : records) {
        normalized.push_back({required_string(record, "provider"),
                              required_string(record, "registry"),
                              required_string(record, "native_id"),
                              required_string(record, "name")});
    }
    return CatalogSuggestions(normalized);
}

std::size_t CatalogSuggestions::size() const noexcept { return entries_.size(); }

std::vector<CatalogSuggestion> CatalogSuggestions::search(const std::string& query,
                                                          std::size_t limit) const {
    return find(query, limit, false);
}

std::vector<CatalogSuggestion> CatalogSuggestions::complete(const std::string& prefix,
                                                            std::size_t limit) const {
    return find(prefix, limit, true);
}

std::vector<CatalogSuggestion> CatalogSuggestions::find(const std::string& query,
                                                        std::size_t limit,
                                                        bool prefix) const {
    limit = std::min(limit, catalog_suggestions_max_limit);
    if (!limit)
        return {};
    const auto needle = fold_ascii(query);
    struct Match {
        const Entry* entry;
        int rank;
    };
    const auto less = [](const Match& a, const Match& b) {
        const auto& x = *a.entry;
        const auto& y = *b.entry;
        const auto& xr = x.suggestion.record;
        const auto& yr = y.suggestion.record;
        return std::tie(a.rank, x.folded_name, x.folded_provider, x.folded_registry,
                        x.folded_id, xr.provider, xr.registry, xr.native_id) <
               std::tie(b.rank, y.folded_name, y.folded_provider, y.folded_registry,
                        y.folded_id, yr.provider, yr.registry, yr.native_id);
    };
    // Keep only the best limit matches, even for very large catalogs.
    std::vector<Match> matches;
    matches.reserve(limit);
    for (const auto& entry : entries_) {
        int rank = 0;
        if (needle.empty()) {
            rank = 0;
        } else if (entry.folded_name == needle || entry.folded_id == needle) {
            rank = 0;
        } else if (starts_with(entry.folded_name, needle) || starts_with(entry.folded_id, needle)) {
            rank = 1;
        } else if (!prefix && (entry.folded_name.find(needle) != std::string::npos ||
                               entry.folded_id.find(needle) != std::string::npos)) {
            rank = 2;
        } else {
            continue;
        }
        Match match{&entry, rank};
        if (matches.size() < limit) {
            matches.push_back(match);
            std::push_heap(matches.begin(), matches.end(), less);
        } else if (less(match, matches.front())) {
            std::pop_heap(matches.begin(), matches.end(), less);
            matches.back() = match;
            std::push_heap(matches.begin(), matches.end(), less);
        }
    }
    std::sort(matches.begin(), matches.end(), less);
    std::vector<CatalogSuggestion> result;
    result.reserve(matches.size());
    for (const auto& match : matches)
        result.push_back(match.entry->suggestion);
    return result;
}

} // namespace cx::upstream_native
