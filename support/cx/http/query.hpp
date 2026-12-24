#pragma once
// SPDX-License-Identifier: Apache-2.0

#ifndef CX_HTTP_BUILDING_MODULE
#include "cx/core/prelude.hpp"
#endif

#include <cstddef>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cx::http {

enum class QueryError {
    invalid_percent_encoding,
    invalid_utf8,
    nul_byte,
    input_too_large,
    too_many_fields,
    decoded_budget_exceeded,
    output_budget_exceeded,
};

struct QueryOptions {
    bool plus_as_space = false;
    bool strip_leading_question_mark = false;
    bool skip_empty_segments = true;
    std::size_t max_input_bytes = 64u * 1024u;
    std::size_t max_fields = 256u;
    std::size_t max_decoded_bytes = 64u * 1024u;
    std::size_t max_output_bytes = 64u * 1024u;
};

struct QueryEntry {
    std::string key;
    std::optional<std::string> value;

    friend bool operator==(const QueryEntry&, const QueryEntry&) = default;
};

class Query {
public:
    Query() = default;
    explicit Query(std::vector<QueryEntry> entries) noexcept;

    static Result<Query, QueryError> parse(TextView input, const QueryOptions& options = {});
    static Result<Query, QueryError> parse_utf8(std::string_view input, const QueryOptions& options = {});
    static Result<Query, QueryError> parse_bytes(std::string_view input, const QueryOptions& options = {});

    Result<std::string, QueryError> encode(const QueryOptions& options = {}) const;
    Result<Text, QueryError> encode_text(const QueryOptions& options = {}) const;

    bool empty() const noexcept { return entries_.empty(); }
    std::size_t size() const noexcept { return entries_.size(); }
    void clear() noexcept { entries_.clear(); }

    const std::vector<QueryEntry>& entries() const& noexcept { return entries_; }
    const std::vector<QueryEntry>& entries() const&& = delete;

    const QueryEntry* entry(std::size_t index) const& noexcept;
    const QueryEntry* entry(std::size_t index) const&& = delete;

    bool contains(std::string_view key) const noexcept;
    std::size_t count(std::string_view key) const noexcept;

    const QueryEntry* find_first(std::string_view key) const& noexcept;
    const QueryEntry* find_first(std::string_view key) const&& = delete;

    std::optional<std::string_view> first_value(std::string_view key) const& noexcept;
    std::optional<std::string_view> first_value(std::string_view key) const&& = delete;

    std::vector<std::optional<std::string_view>> all_values(std::string_view key) const&;
    std::vector<std::optional<std::string_view>> all_values(std::string_view key) const&& = delete;

    Result<std::optional<Text>, QueryError> first_text(std::string_view key) const;
    Result<std::vector<std::optional<Text>>, QueryError> all_texts(std::string_view key) const;

    Result<void, QueryError> append(TextView key, std::optional<TextView> value = std::nullopt);
    Result<void, QueryError> append_utf8(std::string_view key, std::optional<std::string_view> value = std::nullopt);
    void append_bytes(std::string_view key, std::optional<std::string_view> value = std::nullopt);

    Result<void, QueryError> set(TextView key, std::optional<TextView> value = std::nullopt);
    Result<void, QueryError> set_utf8(std::string_view key, std::optional<std::string_view> value = std::nullopt);
    void set_bytes(std::string_view key, std::optional<std::string_view> value = std::nullopt);

    std::size_t remove(std::string_view key) noexcept;

    friend bool operator==(const Query&, const Query&) = default;

private:
    std::vector<QueryEntry> entries_;
};

Result<std::string, QueryError> encode_component_bytes(std::string_view raw, const QueryOptions& options = {});
Result<Text, QueryError> encode_component_text(TextView input, const QueryOptions& options = {});
Result<Text, QueryError> encode_component_utf8(std::string_view input, const QueryOptions& options = {});

Result<std::string, QueryError> decode_component_bytes(std::string_view encoded, const QueryOptions& options = {});
Result<Text, QueryError> decode_component_text(TextView encoded, const QueryOptions& options = {});
Result<Text, QueryError> decode_component_utf8(std::string_view encoded, const QueryOptions& options = {});

} // namespace cx::http
