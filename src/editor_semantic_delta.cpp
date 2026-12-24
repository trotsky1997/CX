// SPDX-License-Identifier: Apache-2.0
#include "editor_semantic_delta.hpp"
#include <limits>
#include <stdexcept>
#include <utility>

namespace cx::editor {
namespace {
constexpr std::size_t record_size = 5;
constexpr std::uint64_t lsp_uint_max = 0x7fffffffULL;

std::uint32_t token_integer(const Json& value) {
    if (!value.is_number_integer())
        throw std::invalid_argument("Semantic token data must contain integers");
    if (!value.is_number_unsigned() && value.get<std::int64_t>() < 0)
        throw std::invalid_argument("Semantic token integers must be nonnegative");
    const auto n = value.get<std::uint64_t>();
    if (n > lsp_uint_max)
        throw std::invalid_argument("Semantic token integer exceeds the LSP uinteger range");
    return static_cast<std::uint32_t>(n);
}

void check_data(const Json& data) {
    if (!data.is_array() || data.size() % record_size != 0)
        throw std::invalid_argument("Semantic token data must be an array of five-integer records");
    for (const auto& value : data) (void)token_integer(value);
    for (std::size_t i = 2; i < data.size(); i += record_size)
        if (token_integer(data[i]) == 0)
            throw std::invalid_argument("Semantic token length must be positive");
}
}

SemanticDeltaCache::SemanticDeltaCache(SemanticDeltaLimits limits) : limits_(limits) {}

void SemanticDeltaCache::clear() {
    entries_.clear();
    cached_integers_ = 0;
}

void SemanticDeltaCache::erase(const string& uri) {
    for (auto it = entries_.begin(); it != entries_.end();) {
        if (it->uri == uri) {
            cached_integers_ -= it->data.size();
            it = entries_.erase(it);
        } else ++it;
    }
}

const SemanticDeltaCache::Entry* SemanticDeltaCache::find_id(const string& uri, const string& id) const {
    for (const auto& entry : entries_)
        if (entry.uri == uri && entry.result_id == id) return &entry;
    return nullptr;
}

const SemanticDeltaCache::Entry* SemanticDeltaCache::find_current(
    const string& uri, std::int64_t version, std::uint64_t snapshot, const Data& data) const {
    for (const auto& entry : entries_)
        if (entry.uri == uri && entry.version == version && entry.snapshot == snapshot && entry.data == data)
            return &entry;
    return nullptr;
}

string SemanticDeltaCache::insert(const string& uri, std::int64_t version,
                                  std::uint64_t snapshot, Data data) {
    if (next_id_ == std::numeric_limits<std::uint64_t>::max())
        throw std::overflow_error("Semantic token result IDs exhausted");
    const string id = "semantic-" + std::to_string(next_id_++);
    const auto count = data.size();
    // FIFO eviction. Subtraction keeps the budget check free of overflow.
    while (!entries_.empty() && (entries_.size() >= limits_.max_results ||
           count > limits_.max_cached_integers - cached_integers_)) {
        cached_integers_ -= entries_.front().data.size();
        entries_.pop_front();
    }
    entries_.push_back({uri, version, snapshot, id, std::move(data)});
    cached_integers_ += count;
    return id;
}

Json SemanticDeltaCache::full(const string& uri, std::int64_t version,
                              std::uint64_t snapshot, const Json& data) {
    return update(uri, version, snapshot, std::nullopt, data);
}

Json SemanticDeltaCache::delta(const string& uri, std::int64_t version,
                               std::uint64_t snapshot, const string& previous_result_id,
                               const Json& data) {
    return update(uri, version, snapshot, previous_result_id, data);
}

Json SemanticDeltaCache::update(const string& uri, std::int64_t version,
                               std::uint64_t snapshot, const std::optional<string>& previous_result_id,
                               const Json& data) {
    check_data(data);
    if (limits_.max_results == 0 || data.size() > limits_.max_result_integers ||
        data.size() > limits_.max_cached_integers || data.size() > lsp_uint_max)
        return Json{{"data", data}};

    Data current;
    current.reserve(data.size());
    for (const auto& value : data) current.push_back(token_integer(value));

    const auto* previous = previous_result_id ? find_id(uri, *previous_result_id) : nullptr;
    // Build the response before insertion, which can evict the previous entry.
    Json edits = Json::array();
    if (previous) {
        const auto& old = previous->data;
        const auto old_records = old.size() / record_size;
        const auto new_records = current.size() / record_size;
        std::size_t prefix = 0;
        auto equal_record = [](const Data& a, std::size_t ai, const Data& b, std::size_t bi) {
            for (std::size_t j = 0; j < record_size; ++j)
                if (a[ai * record_size + j] != b[bi * record_size + j]) return false;
            return true;
        };
        while (prefix < old_records && prefix < new_records && equal_record(old, prefix, current, prefix))
            ++prefix;
        std::size_t suffix = 0;
        while (suffix < old_records - prefix && suffix < new_records - prefix &&
               equal_record(old, old_records - suffix - 1, current, new_records - suffix - 1))
            ++suffix;
        if (prefix != old_records || prefix != new_records) {
            const auto start = prefix * record_size;
            const auto removed = (old_records - prefix - suffix) * record_size;
            const auto end = (new_records - suffix) * record_size;
            Json edit{{"start", start}, {"deleteCount", removed}};
            if (end > start) {
                Json inserted = Json::array();
                for (auto i = start; i < end; ++i) inserted.push_back(current[i]);
                edit["data"] = std::move(inserted);
            }
            edits.push_back(std::move(edit));
        }
    }

    const auto* existing = find_current(uri, version, snapshot, current);
    const string id = existing ? existing->result_id : insert(uri, version, snapshot, std::move(current));
    if (previous) return Json{{"resultId", id}, {"edits", std::move(edits)}};
    return Json{{"resultId", id}, {"data", data}};
}

} // namespace cx::editor
