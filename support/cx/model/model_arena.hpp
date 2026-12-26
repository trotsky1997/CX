#pragma once
// SPDX-License-Identifier: Apache-2.0
#include <cx/core/byte_buffer.hpp>
#include <cx/core/bounded_utf8.hpp>
#include "model_storage.hpp"

namespace cx {

enum class ModelKind : int { null_value, boolean, number, string, array, object };
enum class ModelStatus : int {
    ok, invalid_handle, type_mismatch, out_of_range, duplicate_key, capacity,
    invalid_number, invalid_input, root_exists, exhausted, not_found
};

// Numeric identity only, no pointer into an owning model. valid() means a
// credential is present; each arena access checks owner, epoch and slot.
class ModelHandle {
    unsigned int owner_ = 0;
    unsigned int epoch_ = 0;
    int slot_ = -1;
    friend class ModelArena;
public:
    ModelHandle() noexcept = default;
    [[nodiscard]] bool valid() const noexcept { return owner_ != 0 && slot_ >= 0; }
    [[nodiscard]] int index() const noexcept { return slot_; } // diagnostics, not authority
};

struct ModelWork {
    unsigned int added_nodes = 0;
    unsigned int text_bytes_copied = 0;
    unsigned int key_comparisons = 0;
    unsigned int key_bytes_compared = 0;
    unsigned int number_checks = 0;
    unsigned int utf8_checks = 0;
    unsigned int replacement_nodes = 0;
    unsigned int replacement_bytes = 0;
    bool saturated = false;
};

namespace model_detail {

// Current synchronous, single-thread model surface. Never recycle an owner
// identity or wrap an epoch to resurrect an old node credential.
inline unsigned int next_owner() noexcept {
    static unsigned int last = 0;
    if (last == 4294967295u) return 0;
    ++last;
    return last;
}

inline void add(unsigned int& target, unsigned int amount, bool& saturated) noexcept {
    if (target > 4294967295u - amount) {
        target = 4294967295u;
        saturated = true;
    } else {
        target += amount;
    }
}

struct NumberParts {
    unsigned char digits[32];
    int count = 0;
    int fractional = 0;
    int exponent = 0;
    bool negative = false;
};

inline bool digit(unsigned char byte) noexcept { return byte >= '0' && byte <= '9'; }

// Exact RFC 8259 grammar on the bounded lexeme. Mantissa digits are
// retained for integer extraction. Exponent magnitude saturates at 1000
// solely for i32 classification (token length<=32; huge exponents can
// never cancel that many decimal places). The stored spelling is unchanged.
inline bool parse_number(const unsigned char* text, int size, NumberParts& parts) noexcept {
    if (size < 1 || size > 32) return false;
    int i = 0;
    if (text[i] == '-') {
        parts.negative = true;
        if (++i == size) return false;
    }
    if (text[i] == '0') {
        parts.digits[parts.count++] = 0;
        ++i;
        if (i < size && digit(text[i])) return false;
    } else {
        if (text[i] < '1' || text[i] > '9') return false;
        while (i < size && digit(text[i]))
            parts.digits[parts.count++] = static_cast<unsigned char>(text[i++] - '0');
    }
    if (i < size && text[i] == '.') {
        ++i;
        if (i == size || !digit(text[i])) return false;
        while (i < size && digit(text[i])) {
            parts.digits[parts.count++] = static_cast<unsigned char>(text[i++] - '0');
            ++parts.fractional;
        }
    }
    if (i < size && (text[i] == 'e' || text[i] == 'E')) {
        ++i;
        if (i == size) return false;
        bool negative_exponent = false;
        if (text[i] == '+' || text[i] == '-') {
            negative_exponent = text[i] == '-';
            if (++i == size) return false;
        }
        if (!digit(text[i])) return false;
        int magnitude = 0;
        while (i < size && digit(text[i])) {
            if (magnitude < 1000) {
                magnitude = magnitude * 10 + (text[i] - '0');
                if (magnitude > 1000) magnitude = 1000;
            }
            ++i;
        }
        parts.exponent = negative_exponent ? -magnitude : magnitude;
    }
    return i == size;
}

inline ModelStatus exact_integer(const unsigned char* text, int size, int& output) noexcept {
    NumberParts parts{};
    if (!parse_number(text, size, parts)) return ModelStatus::invalid_number;
    int first = 0;
    while (first < parts.count && parts.digits[first] == 0) ++first;
    if (first == parts.count) { output = 0; return ModelStatus::ok; }

    int last = parts.count;
    int scale = parts.exponent - parts.fractional;
    // Remove only actual zero trailing digits. A nonzero fractional digit
    // is a mathematically non-integral number, not an i32 overflow.
    while (scale < 0) {
        if (last <= first || parts.digits[last - 1] != 0)
            return ModelStatus::type_mismatch;
        --last;
        ++scale;
    }
    const int digits = last - first + scale;
    if (digits > 10) return ModelStatus::out_of_range;
    const unsigned int limit = parts.negative ? 2147483648u : 2147483647u;
    unsigned int result = 0;
    for (int i = 0; i < digits; ++i) {
        const unsigned int d = first + i < last ? parts.digits[first + i] : 0u;
        if (result > (limit - d) / 10u) return ModelStatus::out_of_range;
        result = result * 10u + d;
    }
    if (parts.negative) {
        output = result == 2147483648u ? (-2147483647 - 1) : -static_cast<int>(result);
    } else {
        output = static_cast<int>(result);
    }
    return ModelStatus::ok;
}

} // namespace model_detail

// Bounded owning tree, no heap or unbounded recursion/copy. Only append a
// fresh node to a checked container, so a cycle/second parent cannot arise.
// Columns/pool are initialized only as nodes/bytes become logically live.
class ModelArena {
    ModelIndexStorage kinds_;
    ModelIndexStorage flags_;
    ModelIndexStorage first_;
    ModelIndexStorage last_;
    ModelIndexStorage next_;
    ModelIndexStorage children_;
    ModelIndexStorage depth_;
    ModelIndexStorage key_offset_;
    ModelIndexStorage key_length_;
    ModelIndexStorage value_offset_;
    ModelIndexStorage value_length_;
    unsigned char text_[512];
    unsigned int owner_;
    unsigned int epoch_ = 1;
    int nodes_ = 0;
    int used_ = 0;
    int deepest_ = 0;
    int node_limit_ = 64;
    int text_limit_ = 512;
    int depth_limit_ = 16;
    ModelWork work_{};

    void count(unsigned int& value, unsigned int amount = 1u) noexcept {
        model_detail::add(value, amount, work_.saturated);
    }

    bool owns(ModelHandle handle) const noexcept {
        return owner_ != 0 && handle.owner_ == owner_ &&
               handle.epoch_ == epoch_ && handle.slot_ >= 0 && handle.slot_ < nodes_;
    }

    void handle(int slot, ModelHandle& output) const noexcept {
        output.owner_ = owner_;
        output.epoch_ = epoch_;
        output.slot_ = slot;
    }

    bool container(int slot) const noexcept {
        return kinds_[slot] == static_cast<int>(ModelKind::array) ||
               kinds_[slot] == static_cast<int>(ModelKind::object);
    }

    bool equal_key(int slot, const ByteBuffer& key, bool measured) noexcept {
        if (measured) count(work_.key_comparisons);
        if (key_length_[slot] != key.size()) return false;
        for (int i = 0; i < key.size(); ++i) {
            unsigned int byte = 0;
            if (!key.try_read(i, byte)) return false;
            if (measured) count(work_.key_bytes_compared);
            if (text_[key_offset_[slot] + i] != byte) return false;
        }
        return true;
    }

    bool equal_key_read(int slot, const ByteBuffer& key) const noexcept {
        if (key_length_[slot] != key.size()) return false;
        for (int i = 0; i < key.size(); ++i) {
            unsigned int byte = 0;
            if (!key.try_read(i, byte) || text_[key_offset_[slot] + i] != byte) return false;
        }
        return true;
    }

    bool copy_text(int offset, const ByteBuffer& input) noexcept {
        for (int i = 0; i < input.size(); ++i) {
            unsigned int byte = 0;
            if (!input.try_read(i, byte)) return false;
            text_[offset + i] = static_cast<unsigned char>(byte);
            count(work_.text_bytes_copied);
        }
        return true;
    }

    ModelStatus copy_out(int offset, int length, ByteBuffer& output) const noexcept {
        if (offset < 0 || length < 0 || offset > used_ || length > used_ - offset)
            return ModelStatus::invalid_input;
        if (length > output.capacity()) return ModelStatus::capacity;
        // After the complete capacity/range preflight each byte append is
        // guaranteed by the ByteBuffer contract. Only selected bytes copy.
        output.clear();
        for (int i = 0; i < length; ++i)
            if (!output.try_append(text_[offset + i])) return ModelStatus::capacity;
        return ModelStatus::ok;
    }

    ModelStatus insert(int parent, bool has_key, const ByteBuffer& key,
                       ModelKind kind, bool flag, const ByteBuffer& content,
                       ModelHandle& output) noexcept {
        if (owner_ == 0) return ModelStatus::exhausted;
        const int depth = parent < 0 ? 0 : depth_[parent] + 1;
        if (nodes_ >= node_limit_ || depth > depth_limit_) return ModelStatus::capacity;
        if ((!has_key && !key.empty()) || (kind != ModelKind::boolean && flag))
            return ModelStatus::invalid_input;
        // Typed representation is established before publishing any node.
        switch (kind) {
        case ModelKind::null_value:
        case ModelKind::boolean:
        case ModelKind::array:
        case ModelKind::object:
            if (!content.empty()) return ModelStatus::invalid_input;
            break;
        case ModelKind::number: {
            count(work_.number_checks);
            if (content.size() < 1 || content.size() > 32) return ModelStatus::invalid_number;
            unsigned char bytes[32];
            for (int i = 0; i < content.size(); ++i) {
                unsigned int byte = 0;
                if (!content.try_read(i, byte)) return ModelStatus::invalid_number;
                bytes[i] = static_cast<unsigned char>(byte);
            }
            model_detail::NumberParts parts{};
            if (!model_detail::parse_number(bytes, content.size(), parts))
                return ModelStatus::invalid_number;
            break;
        }
        case ModelKind::string: {
            count(work_.utf8_checks);
            const Utf8Validation checked = validate_utf8(content);
            if (!checked.valid()) return ModelStatus::invalid_input;
            break;
        }
        default:
            return ModelStatus::invalid_input;
        }
        if (has_key) {
            count(work_.utf8_checks);
            const Utf8Validation checked = validate_utf8(key);
            if (!checked.valid()) return ModelStatus::invalid_input;
            for (int current = first_[parent]; current >= 0; current = next_[current])
                if (equal_key(current, key, true)) return ModelStatus::duplicate_key;
        }
        const int key_bytes = has_key ? key.size() : 0;
        const bool has_value_text = kind == ModelKind::string || kind == ModelKind::number;
        const int value_bytes = has_value_text ? content.size() : 0;
        if (key_bytes > text_limit_ - used_ || value_bytes > text_limit_ - used_ - key_bytes)
            return ModelStatus::capacity;

        const int key_start = used_;
        const int value_start = used_ + key_bytes;
        if (has_key && !copy_text(key_start, key)) return ModelStatus::invalid_input;
        if (has_value_text && !copy_text(value_start, content)) return ModelStatus::invalid_input;

        const int slot = nodes_;
        kinds_[slot] = static_cast<int>(kind);
        flags_[slot] = flag ? 1 : 0;
        first_[slot] = -1;
        last_[slot] = -1;
        next_[slot] = -1;
        children_[slot] = 0;
        depth_[slot] = depth;
        key_offset_[slot] = has_key ? key_start : -1;
        key_length_[slot] = key_bytes;
        value_offset_[slot] = has_value_text ? value_start : -1;
        value_length_[slot] = value_bytes;
        ++nodes_;
        used_ += key_bytes + value_bytes;
        if (depth > deepest_) deepest_ = depth;
        if (parent >= 0) {
            if (last_[parent] < 0) first_[parent] = slot;
            else next_[last_[parent]] = slot;
            last_[parent] = slot;
            ++children_[parent];
        }
        count(work_.added_nodes);
        handle(slot, output);
        return ModelStatus::ok;
    }

public:
    ModelArena() noexcept : owner_(model_detail::next_owner()) {}
    ModelArena(const ModelArena&) = delete;
    ModelArena& operator=(const ModelArena&) = delete;
    ModelArena(ModelArena&&) = delete;
    ModelArena& operator=(ModelArena&&) = delete;

    [[nodiscard]] int node_count() const noexcept { return nodes_; }
    [[nodiscard]] int text_bytes() const noexcept { return used_; }
    [[nodiscard]] int max_depth() const noexcept { return deepest_; }
    [[nodiscard]] int node_limit() const noexcept { return node_limit_; }
    [[nodiscard]] int text_limit() const noexcept { return text_limit_; }
    [[nodiscard]] int depth_limit() const noexcept { return depth_limit_; }

    [[nodiscard]] bool try_set_limits(int nodes, int text, int depth) noexcept {
        if (nodes_ != 0 || nodes < 1 || nodes > 64 || text < 0 || text > 512 ||
            depth < 0 || depth > 16) return false;
        node_limit_ = nodes;
        text_limit_ = text;
        depth_limit_ = depth;
        return true;
    }
    void observe(ModelWork& output) const noexcept { output = work_; }

    [[nodiscard]] ModelStatus reset() noexcept {
        if (owner_ == 0 || epoch_ == 4294967295u) return ModelStatus::exhausted;
        ++epoch_;
        nodes_ = 0; used_ = 0; deepest_ = 0;
        return ModelStatus::ok;
    }

    // Explicit bounded commit, never implicit whole-arena copy. Destination
    // limits are retained and old destination handles invalidated only after
    // successful preflight and copying every used node/text byte.
    [[nodiscard]] ModelStatus replace_from(const ModelArena& source) noexcept {
        if (this == &source) return ModelStatus::ok;
        if (owner_ == 0 || source.owner_ == 0 || epoch_ == 4294967295u)
            return ModelStatus::exhausted;
        if (source.nodes_ > node_limit_ || source.used_ > text_limit_ ||
            source.deepest_ > depth_limit_) return ModelStatus::capacity;
        for (int i = 0; i < source.nodes_; ++i) {
            kinds_[i] = source.kinds_[i]; flags_[i] = source.flags_[i];
            first_[i] = source.first_[i]; last_[i] = source.last_[i];
            next_[i] = source.next_[i]; children_[i] = source.children_[i];
            depth_[i] = source.depth_[i]; key_offset_[i] = source.key_offset_[i];
            key_length_[i] = source.key_length_[i];
            value_offset_[i] = source.value_offset_[i]; value_length_[i] = source.value_length_[i];
            count(work_.replacement_nodes);
        }
        for (int i = 0; i < source.used_; ++i) {
            text_[i] = source.text_[i];
            count(work_.replacement_bytes);
        }
        nodes_ = source.nodes_; used_ = source.used_; deepest_ = source.deepest_;
        ++epoch_;
        return ModelStatus::ok;
    }

    [[nodiscard]] ModelStatus add_root(ModelKind kind, bool flag,
                                       const ByteBuffer& content, ModelHandle& output) noexcept {
        if (nodes_ != 0) return ModelStatus::root_exists;
        const ByteBuffer empty;
        return insert(-1, false, empty, kind, flag, content, output);
    }

    [[nodiscard]] ModelStatus append(ModelHandle parent, bool has_key,
                                     const ByteBuffer& key, ModelKind kind, bool flag,
                                     const ByteBuffer& content, ModelHandle& output) noexcept {
        if (!owns(parent)) return ModelStatus::invalid_handle;
        const int slot = parent.slot_;
        if (!container(slot)) return ModelStatus::type_mismatch;
        if (has_key != (kinds_[slot] == static_cast<int>(ModelKind::object)))
            return ModelStatus::invalid_input;
        return insert(slot, has_key, key, kind, flag, content, output);
    }

    [[nodiscard]] ModelStatus root(ModelHandle& output) const noexcept {
        if (nodes_ == 0) return ModelStatus::not_found;
        handle(0, output);
        return ModelStatus::ok;
    }
    [[nodiscard]] ModelStatus kind(ModelHandle node, ModelKind& output) const noexcept {
        if (!owns(node)) return ModelStatus::invalid_handle;
        output = static_cast<ModelKind>(kinds_[node.slot_]);
        return ModelStatus::ok;
    }
    [[nodiscard]] ModelStatus boolean(ModelHandle node, bool& output) const noexcept {
        if (!owns(node)) return ModelStatus::invalid_handle;
        if (kinds_[node.slot_] != static_cast<int>(ModelKind::boolean)) return ModelStatus::type_mismatch;
        output = flags_[node.slot_] != 0;
        return ModelStatus::ok;
    }
    [[nodiscard]] ModelStatus integer(ModelHandle node, int& output) const noexcept {
        if (!owns(node)) return ModelStatus::invalid_handle;
        const int slot = node.slot_;
        if (kinds_[slot] != static_cast<int>(ModelKind::number)) return ModelStatus::type_mismatch;
        return model_detail::exact_integer(text_ + value_offset_[slot], value_length_[slot], output);
    }
    [[nodiscard]] ModelStatus string(ModelHandle node, ByteBuffer& output) const noexcept {
        if (!owns(node)) return ModelStatus::invalid_handle;
        const int slot = node.slot_;
        if (kinds_[slot] != static_cast<int>(ModelKind::string)) return ModelStatus::type_mismatch;
        return copy_out(value_offset_[slot], value_length_[slot], output);
    }
    [[nodiscard]] ModelStatus number_text(ModelHandle node, ByteBuffer& output) const noexcept {
        if (!owns(node)) return ModelStatus::invalid_handle;
        const int slot = node.slot_;
        if (kinds_[slot] != static_cast<int>(ModelKind::number)) return ModelStatus::type_mismatch;
        return copy_out(value_offset_[slot], value_length_[slot], output);
    }
    [[nodiscard]] ModelStatus key(ModelHandle node, ByteBuffer& output) const noexcept {
        if (!owns(node)) return ModelStatus::invalid_handle;
        const int slot = node.slot_;
        if (key_offset_[slot] < 0) return ModelStatus::not_found;
        return copy_out(key_offset_[slot], key_length_[slot], output);
    }
    [[nodiscard]] ModelStatus size(ModelHandle node, int& output) const noexcept {
        if (!owns(node)) return ModelStatus::invalid_handle;
        if (!container(node.slot_)) return ModelStatus::type_mismatch;
        output = children_[node.slot_];
        return ModelStatus::ok;
    }
    [[nodiscard]] ModelStatus first_child(ModelHandle node, ModelHandle& output) const noexcept {
        if (!owns(node)) return ModelStatus::invalid_handle;
        const int slot = node.slot_;
        if (!container(slot)) return ModelStatus::type_mismatch;
        if (first_[slot] < 0) return ModelStatus::not_found;
        handle(first_[slot], output);
        return ModelStatus::ok;
    }
    [[nodiscard]] ModelStatus next_sibling(ModelHandle node, ModelHandle& output) const noexcept {
        if (!owns(node)) return ModelStatus::invalid_handle;
        const int next = next_[node.slot_];
        if (next < 0) return ModelStatus::not_found;
        handle(next, output);
        return ModelStatus::ok;
    }
    [[nodiscard]] ModelStatus child_at(ModelHandle node, int index, ModelHandle& output) const noexcept {
        if (!owns(node)) return ModelStatus::invalid_handle;
        const int slot = node.slot_;
        if (!container(slot)) return ModelStatus::type_mismatch;
        if (index < 0 || index >= children_[slot]) return ModelStatus::out_of_range;
        int current = first_[slot];
        for (int i = 0; i < index; ++i) current = next_[current];
        handle(current, output);
        return ModelStatus::ok;
    }
    [[nodiscard]] ModelStatus find(ModelHandle node, const ByteBuffer& key,
                                   ModelHandle& output) const noexcept {
        if (!owns(node)) return ModelStatus::invalid_handle;
        const int slot = node.slot_;
        if (kinds_[slot] != static_cast<int>(ModelKind::object)) return ModelStatus::type_mismatch;
        for (int current = first_[slot]; current >= 0; current = next_[current]) {
            if (equal_key_read(current, key)) {
                handle(current, output);
                return ModelStatus::ok;
            }
        }
        return ModelStatus::not_found;
    }
};

} // namespace cx
