// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace cx::http::hpack {

// Owns both strings. HTTP/2 pseudo-header names are supported directly.
// HPACK preserves field order and duplicates. HTTP/2 message validation is
// the responsibility of the layer consuming the decoded fields.
struct Field {
    std::string name;
    std::string value;
    bool never_index = false;
    bool operator==(const Field&) const = default;
};

using Block = std::vector<std::uint8_t>;

enum class ErrorCode {
    truncated,
    integer_overflow,
    invalid_index,
    unsupported_huffman,
    invalid_huffman,
    invalid_table_size,
    misplaced_table_size,
    required_table_size,
    header_list_limit
};

struct Error {
    ErrorCode code;
    std::size_t offset;
    bool operator==(const Error&) const = default;
};

template<class T>
using Result = std::expected<T, Error>;

struct Limits {
    // HTTP/2 header-list accounting includes 32 bytes per field.
    std::size_t max_fields = 128;
    std::size_t max_header_list_bytes = 65536;
};

namespace detail {
class Table {
public:
    explicit Table(std::uint32_t capacity = 4096) : capacity_(capacity) {}
    void resize(std::uint32_t capacity);
    void insert(const Field& field);
    const Field* dynamic(std::uint64_t index) const noexcept;
    std::uint32_t capacity() const noexcept { return capacity_; }
    std::size_t bytes() const noexcept { return bytes_; }
    std::size_t entries() const noexcept { return entries_.size(); }
private:
    void evict();
    std::deque<Field> entries_;
    std::uint32_t capacity_;
    std::size_t bytes_ = 0;
};
} // namespace detail

// Maintain one encoder and one decoder per HTTP/2 connection direction.
// The caller supplies the peer's permitted table size to the encoder and the
// locally advertised maximum to the decoder when SETTINGS take effect.
class Encoder {
public:
    explicit Encoder(std::uint32_t table_size = 4096, Limits limits = {});
    void use_huffman(bool value=true) noexcept { huffman_=value; }
    void set_table_size(std::uint32_t size);
    Result<Block> encode(std::span<const Field> fields);
    std::size_t table_bytes() const noexcept { return table_.bytes(); }
    std::size_t table_entries() const noexcept { return table_.entries(); }
    std::uint32_t table_size() const noexcept { return table_.capacity(); }
private:
    detail::Table table_;
    Limits limits_;
    std::optional<std::uint32_t> pending_min_;
    bool pending_update_ = false;
    bool huffman_ = false;
};

class Decoder {
public:
    explicit Decoder(std::uint32_t max_table_size = 4096, Limits limits = {});
    void set_max_table_size(std::uint32_t size);
    Result<std::vector<Field>> decode(std::span<const std::uint8_t> block);
    std::size_t table_bytes() const noexcept { return table_.bytes(); }
    std::size_t table_entries() const noexcept { return table_.entries(); }
    std::uint32_t table_size() const noexcept { return table_.capacity(); }
private:
    detail::Table table_;
    std::uint32_t max_table_size_;
    Limits limits_;
    std::optional<std::uint32_t> required_max_;
};

} // namespace cx::http::hpack
