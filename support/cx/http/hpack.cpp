// SPDX-License-Identifier: Apache-2.0
#include <cx/http/hpack.hpp>
#include <cx/http/hpack_huffman.hpp>

#include <algorithm>
#include <array>
#include <limits>
#include <string_view>
#include <utility>

namespace cx::http::hpack {
namespace {

struct StaticField {
    std::string_view name;
    std::string_view value;
};

// RFC 7541 Appendix A. Array position zero corresponds to index one.
constexpr std::array<StaticField, 61> static_table{{
    {":authority", ""},
    {":method", "GET"},
    {":method", "POST"},
    {":path", "/"},
    {":path", "/index.html"},
    {":scheme", "http"},
    {":scheme", "https"},
    {":status", "200"},
    {":status", "204"},
    {":status", "206"},
    {":status", "304"},
    {":status", "400"},
    {":status", "404"},
    {":status", "500"},
    {"accept-charset", ""},
    {"accept-encoding", "gzip, deflate"},
    {"accept-language", ""},
    {"accept-ranges", ""},
    {"accept", ""},
    {"access-control-allow-origin", ""},
    {"age", ""},
    {"allow", ""},
    {"authorization", ""},
    {"cache-control", ""},
    {"content-disposition", ""},
    {"content-encoding", ""},
    {"content-language", ""},
    {"content-length", ""},
    {"content-location", ""},
    {"content-range", ""},
    {"content-type", ""},
    {"cookie", ""},
    {"date", ""},
    {"etag", ""},
    {"expect", ""},
    {"expires", ""},
    {"from", ""},
    {"host", ""},
    {"if-match", ""},
    {"if-modified-since", ""},
    {"if-none-match", ""},
    {"if-range", ""},
    {"if-unmodified-since", ""},
    {"last-modified", ""},
    {"link", ""},
    {"location", ""},
    {"max-forwards", ""},
    {"proxy-authenticate", ""},
    {"proxy-authorization", ""},
    {"range", ""},
    {"referer", ""},
    {"refresh", ""},
    {"retry-after", ""},
    {"server", ""},
    {"set-cookie", ""},
    {"strict-transport-security", ""},
    {"transfer-encoding", ""},
    {"user-agent", ""},
    {"vary", ""},
    {"via", ""},
    {"www-authenticate", ""}
}};

bool field_size(const Field& field, std::size_t limit, std::size_t& size) noexcept {
    if (limit < 32 || field.name.size() > limit - 32) return false;
    const auto remaining = limit - 32 - field.name.size();
    if (field.value.size() > remaining) return false;
    size = 32 + field.name.size() + field.value.size();
    return true;
}

void write_integer(Block& out, std::uint64_t value, unsigned prefix, std::uint8_t flags) {
    const auto mask = static_cast<std::uint8_t>((1u << prefix) - 1u);
    if (value < mask) {
        out.push_back(static_cast<std::uint8_t>(flags | value));
        return;
    }
    out.push_back(static_cast<std::uint8_t>(flags | mask));
    value -= mask;
    while (value >= 128) {
        out.push_back(static_cast<std::uint8_t>((value & 127u) | 128u));
        value >>= 7;
    }
    out.push_back(static_cast<std::uint8_t>(value));
}

void write_string(Block& out, std::string_view value, bool huffman) {
    if(huffman) {
        auto encoded=huffman_encode(value,value.size());
        if(encoded && encoded->size()<value.size()) {
            write_integer(out,encoded->size(),7,0x80);
            out.insert(out.end(),encoded->begin(),encoded->end());return;
        }
    }
    write_integer(out, value.size(), 7, 0);
    for (unsigned char c : value) out.push_back(c);
}

class Reader {
public:
    explicit Reader(std::span<const std::uint8_t> input) : input_(input) {}
    std::size_t position() const noexcept { return pos_; }
    bool empty() const noexcept { return pos_ == input_.size(); }
    std::uint8_t peek() const noexcept { return input_[pos_]; }

    Result<std::uint64_t> integer(unsigned prefix) {
        const auto start = pos_;
        if (empty()) return std::unexpected(Error{ErrorCode::truncated, pos_});
        const auto mask = static_cast<std::uint8_t>((1u << prefix) - 1u);
        std::uint64_t value = input_[pos_++] & mask;
        if (value < mask) return value;
        unsigned shift = 0;
        for (;;) {
            if (empty()) return std::unexpected(Error{ErrorCode::truncated, pos_});
            const auto b = input_[pos_++];
            const auto payload = static_cast<std::uint64_t>(b & 127u);
            if (shift >= 64 || payload > ((std::numeric_limits<std::uint64_t>::max() - value) >> shift))
                return std::unexpected(Error{ErrorCode::integer_overflow, start});
            value += payload << shift;
            if ((b & 128u) == 0) return value;
            shift += 7;
        }
    }

    Result<std::string> string(std::size_t limit) {
        const auto start = pos_;
        if (empty()) return std::unexpected(Error{ErrorCode::truncated, pos_});
        const bool huffman = (peek() & 128u) != 0;
        auto length = integer(7);
        if (!length) return std::unexpected(length.error());
        if (*length > input_.size() - pos_)
            return std::unexpected(Error{ErrorCode::truncated, pos_});
        if(huffman) {
            auto decoded=huffman_decode(input_.subspan(pos_,static_cast<std::size_t>(*length)),limit);
            if(!decoded)return std::unexpected(Error{decoded.error().code,pos_+decoded.error().offset});
            pos_+=static_cast<std::size_t>(*length);return decoded;
        }
        if (*length > limit) return std::unexpected(Error{ErrorCode::header_list_limit, start});
        const auto count = static_cast<std::size_t>(*length);
        std::string result;
        if (count != 0) result.assign(reinterpret_cast<const char*>(input_.data() + pos_), count);
        pos_ += count;
        return result;
    }
private:
    std::span<const std::uint8_t> input_;
    std::size_t pos_ = 0;
};

Result<Field> lookup(const detail::Table& table, std::uint64_t index, std::size_t offset) {
    if (index == 0) return std::unexpected(Error{ErrorCode::invalid_index, offset});
    if (index <= static_table.size()) {
        const auto& f = static_table[static_cast<std::size_t>(index - 1)];
        return Field{std::string(f.name), std::string(f.value), false};
    }
    const auto* f = table.dynamic(index - static_table.size());
    if (!f) return std::unexpected(Error{ErrorCode::invalid_index, offset});
    return *f;
}

struct Match {
    std::uint64_t exact = 0;
    std::uint64_t name = 0;
};

Match find_field(const detail::Table& table, const Field& field) {
    Match match;
    auto consider = [&](std::uint64_t index, std::string_view name, std::string_view value) {
        if (name != field.name) return;
        if (match.name == 0) match.name = index;
        if (value == field.value && match.exact == 0) match.exact = index;
    };
    for (std::size_t i = 0; i < static_table.size(); ++i)
        consider(i + 1, static_table[i].name, static_table[i].value);
    for (std::size_t i = 0; i < table.entries(); ++i) {
        const auto index = static_table.size() + 1 + i;
        const auto* f = table.dynamic(i + 1);
        consider(index, f->name, f->value);
    }
    return match;
}

bool account(const Field& field, const Limits& limits, std::size_t& bytes) noexcept {
    std::size_t size = 0;
    if (!field_size(field, limits.max_header_list_bytes - bytes, size)) return false;
    bytes += size;
    return true;
}

} // namespace

void detail::Table::evict() {
    const auto& f = entries_.back();
    bytes_ -= 32 + f.name.size() + f.value.size();
    entries_.pop_back();
}

void detail::Table::resize(std::uint32_t capacity) {
    capacity_ = capacity;
    while (bytes_ > capacity_) evict();
}

void detail::Table::insert(const Field& field) {
    std::size_t size = 0;
    if (!field_size(field, capacity_, size)) {
        entries_.clear();
        bytes_ = 0;
        return;
    }
    while (bytes_ > capacity_ - size) evict();
    entries_.push_front(Field{field.name, field.value, false});
    bytes_ += size;
}

const Field* detail::Table::dynamic(std::uint64_t index) const noexcept {
    if (index == 0 || index > entries_.size()) return nullptr;
    return &entries_[static_cast<std::size_t>(index - 1)];
}

Encoder::Encoder(std::uint32_t table_size, Limits limits)
    : table_(4096), limits_(limits) {
    set_table_size(table_size);
}

void Encoder::set_table_size(std::uint32_t size) {
    if (size == table_.capacity()) return;
    if (!pending_min_ || size < *pending_min_) pending_min_ = size;
    pending_update_ = true;
    table_.resize(size);
}

Result<Block> Encoder::encode(std::span<const Field> fields) {
    if (fields.size() > limits_.max_fields)
        return std::unexpected(Error{ErrorCode::header_list_limit, 0});
    std::size_t bytes = 0;
    for (const auto& field : fields)
        if (!account(field, limits_, bytes))
            return std::unexpected(Error{ErrorCode::header_list_limit, 0});

    auto table = table_;
    Block out;
    if (pending_update_) {
        if (*pending_min_ < table.capacity()) write_integer(out, *pending_min_, 5, 0x20);
        write_integer(out, table.capacity(), 5, 0x20);
    }
    for (const auto& field : fields) {
        const auto match = find_field(table, field);
        if (!field.never_index && match.exact != 0) {
            write_integer(out, match.exact, 7, 0x80);
            continue;
        }
        // Sensitive fields always use the never-indexed representation.
        // Oversized fields need no insertion and must not flush useful entries.
        std::size_t size = 0;
        const bool index = !field.never_index && field_size(field, table.capacity(), size);
        write_integer(out, match.name, index ? 6 : 4,
                      static_cast<std::uint8_t>(index ? 0x40 : (field.never_index ? 0x10 : 0x00)));
        if (match.name == 0) write_string(out, field.name,huffman_);
        write_string(out, field.value,huffman_);
        if (index) table.insert(field);
    }
    table_ = std::move(table);
    pending_min_.reset();
    pending_update_ = false;
    return out;
}

Decoder::Decoder(std::uint32_t max_table_size, Limits limits)
    : table_(4096), max_table_size_(max_table_size), limits_(limits) {
    if (max_table_size < 4096) required_max_ = max_table_size;
}

void Decoder::set_max_table_size(std::uint32_t size) {
    max_table_size_ = size;
    if (size < table_.capacity() && (!required_max_ || size < *required_max_))
        required_max_ = size;
}

Result<std::vector<Field>> Decoder::decode(std::span<const std::uint8_t> block) {
    auto table = table_;
    auto required = required_max_;
    Reader reader(block);
    std::vector<Field> fields;
    std::size_t bytes = 0;
    bool saw_field = false;
    while (!reader.empty()) {
        const auto start = reader.position();
        const auto b = reader.peek();
        if ((b & 0xe0u) == 0x20u) {
            if (saw_field) return std::unexpected(Error{ErrorCode::misplaced_table_size, start});
            auto size = reader.integer(5);
            if (!size) return std::unexpected(size.error());
            if (*size > max_table_size_)
                return std::unexpected(Error{ErrorCode::invalid_table_size, start});
            if (required && *size > *required)
                return std::unexpected(Error{ErrorCode::required_table_size, start});
            required.reset();
            table.resize(static_cast<std::uint32_t>(*size));
            continue;
        }
        if (required) return std::unexpected(Error{ErrorCode::required_table_size, start});
        saw_field = true;
        if (fields.size() >= limits_.max_fields)
            return std::unexpected(Error{ErrorCode::header_list_limit, start});
        Field field;
        bool insert = false;
        if ((b & 0x80u) != 0) {
            auto index = reader.integer(7);
            if (!index) return std::unexpected(index.error());
            auto found = lookup(table, *index, start);
            if (!found) return std::unexpected(found.error());
            field = std::move(*found);
        } else {
            insert = (b & 0x40u) != 0;
            field.never_index = !insert && (b & 0x10u) != 0;
            auto index = reader.integer(insert ? 6 : 4);
            if (!index) return std::unexpected(index.error());
            const auto budget = limits_.max_header_list_bytes - bytes;
            if (budget < 32) return std::unexpected(Error{ErrorCode::header_list_limit, start});
            if (*index == 0) {
                auto name = reader.string(budget - 32);
                if (!name) return std::unexpected(name.error());
                field.name = std::move(*name);
            } else {
                auto found = lookup(table, *index, start);
                if (!found) return std::unexpected(found.error());
                field.name = std::move(found->name);
            }
            if (field.name.size() > budget - 32)
                return std::unexpected(Error{ErrorCode::header_list_limit, start});
            auto value = reader.string(budget - 32 - field.name.size());
            if (!value) return std::unexpected(value.error());
            field.value = std::move(*value);
        }
        if (!account(field, limits_, bytes))
            return std::unexpected(Error{ErrorCode::header_list_limit, start});
        if (insert) table.insert(field);
        fields.push_back(std::move(field));
    }
    if (required) return std::unexpected(Error{ErrorCode::required_table_size, reader.position()});
    table_ = std::move(table);
    required_max_ = required;
    return fields;
}

} // namespace cx::http::hpack
