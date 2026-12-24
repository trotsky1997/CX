// SPDX-License-Identifier: Apache-2.0
#include "gguf_bpe_tokenizer.hpp"

#include <algorithm>
#include <limits>
#include <new>
#include <queue>
#include <stdexcept>
#include <tuple>

namespace cx::tensor {
namespace {

[[noreturn]] void invalid(const char* message) {
    throw Error{ErrorCode::invalid_data, message};
}
[[noreturn]] void overflow(const char* message) {
    throw Error{ErrorCode::overflow, message};
}

template<class T, class F>
Result<T> guarded(F&& f) {
    try {
        return f();
    } catch (const Error& error) {
        return std::unexpected(error);
    } catch (const std::bad_alloc&) {
        return std::unexpected(Error{ErrorCode::allocation, "Tokenizer allocation failed"});
    } catch (const std::length_error&) {
        return std::unexpected(Error{ErrorCode::overflow, "Tokenizer container size exceeded"});
    }
}

void add_bounded(std::size_t& total, std::size_t amount, std::size_t limit,
                 const char* message) {
    if (total > limit || amount > limit - total) overflow(message);
    total += amount;
}

int hex_digit(char c) noexcept {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

int byte_value(std::string_view text) noexcept {
    if (text.size() != 6 || text[0] != '<' || text[1] != '0' ||
        text[2] != 'x' || text[5] != '>') return -1;
    const int hi = hex_digit(text[3]);
    const int lo = hex_digit(text[4]);
    return hi < 0 || lo < 0 ? -1 : hi * 16 + lo;
}

std::uint64_t little_endian(const std::vector<std::uint8_t>& bytes,
                            std::size_t& pos, unsigned width) {
    if (pos > bytes.size() || width > bytes.size() - pos)
        invalid("Truncated GGUF tokenizer array");
    std::uint64_t value = 0;
    for (unsigned i = 0; i < width; ++i)
        value |= std::uint64_t(bytes[pos++]) << (8 * i);
    return value;
}

const gguf::MetadataEntry* find_entry(std::span<const gguf::MetadataEntry> metadata,
                                      std::string_view key) {
    const gguf::MetadataEntry* found = nullptr;
    for (const auto& entry : metadata) {
        if (entry.key != key) continue;
        if (found) invalid("Duplicate tokenizer metadata key");
        found = &entry;
    }
    return found;
}

const gguf::Array& array_value(const gguf::MetadataEntry* entry,
                              std::uint32_t element_type, std::size_t limit) {
    if (!entry || entry->type != 9) invalid("Missing or invalid tokenizer array");
    const auto* array = std::get_if<gguf::Array>(&entry->value);
    if (!array || array->element_type != element_type)
        invalid("Unexpected tokenizer array element type");
    if (array->count > limit) overflow("Tokenizer array count exceeds limit");
    return *array;
}

std::vector<std::string> string_array(const gguf::Array& array,
                                      std::size_t item_limit, std::size_t total_limit) {
    std::vector<std::string> result;
    std::size_t pos = 0, total = 0;
    for (std::uint64_t i = 0; i < array.count; ++i) {
        const auto length = little_endian(array.bytes, pos, 8);
        if (length > item_limit) overflow("Tokenizer string exceeds limit");
        const auto n = static_cast<std::size_t>(length);
        add_bounded(total, n, total_limit, "Tokenizer strings exceed limit");
        if (n > array.bytes.size() - pos) invalid("Truncated tokenizer string");
        result.emplace_back(reinterpret_cast<const char*>(array.bytes.data() + pos), n);
        pos += n;
    }
    if (pos != array.bytes.size()) invalid("Trailing tokenizer array data");
    return result;
}

} // namespace

Result<GgufBpeTokenizer> GgufBpeTokenizer::create(
    std::span<const GgufBpeToken> tokens, std::span<const GgufBpeMerge> merges,
    GgufBpeOptions options) {
    return guarded<GgufBpeTokenizer>([&] {
        const auto& lim = options.limits;
        if (tokens.empty()) invalid("Empty tokenizer vocabulary");
        if (tokens.size() > lim.max_tokens || merges.size() > lim.max_merges)
            overflow("Tokenizer vocabulary or merge count exceeds limit");
        if (options.unknown_id && *options.unknown_id >= tokens.size())
            invalid("Unknown token ID out of range");
        GgufBpeTokenizer out;
        out.options_ = options;
        std::map<std::string, std::size_t, std::less<>> all;
        std::size_t total = 0;
        for (std::size_t id = 0; id < tokens.size(); ++id) {
            const auto& token = tokens[id];
            if (token.text.empty() || token.type < 1 || token.type > 6)
                invalid("Invalid tokenizer token");
            if (token.text.size() > lim.max_token_bytes)
                overflow("Tokenizer token exceeds limit");
            add_bounded(total, token.text.size(), lim.max_vocabulary_bytes,
                        "Tokenizer vocabulary bytes exceed limit");
            if (!all.emplace(token.text, id).second) invalid("Duplicate tokenizer token");
            if (token.type == 1) out.normal_.emplace(token.text, id);
            if (token.type == 6) {
                const int byte = byte_value(token.text);
                if (byte < 0) invalid("Invalid byte token spelling");
                auto& slot = out.bytes_[static_cast<unsigned>(byte)];
                if (slot) invalid("Duplicate byte token value");
                slot = id;
            }
        }
        if (options.unknown_id && tokens[*options.unknown_id].type != 2)
            invalid("Unknown token ID must reference an unknown token");
        total = 0;
        for (std::size_t rank = 0; rank < merges.size(); ++rank) {
            const auto& merge = merges[rank];
            add_bounded(total, merge.left.size(), lim.max_merge_bytes, "Merge bytes exceed limit");
            add_bounded(total, merge.right.size(), lim.max_merge_bytes, "Merge bytes exceed limit");
            if (merge.left.empty() || merge.right.empty()) invalid("Empty merge operand");
            const auto left = all.find(merge.left);
            const auto right = all.find(merge.right);
            if (left == all.end() || right == all.end() ||
                tokens[left->second].type != 1 || tokens[right->second].type != 1)
                invalid("Merge operand is not a normal token");
            if (merge.left.size() > lim.max_token_bytes ||
                merge.right.size() > lim.max_token_bytes - merge.left.size())
                overflow("Merged token exceeds limit");
            const auto combined = all.find(merge.left + merge.right);
            if (combined == all.end() || tokens[combined->second].type != 1)
                invalid("Merge result is not a normal token");
            if (!out.rules_.emplace(Pair{left->second, right->second},
                                    Rule{rank, combined->second}).second)
                invalid("Duplicate merge rule");
        }
        out.tokens_.assign(tokens.begin(), tokens.end());
        return out;
    });
}

Result<GgufBpeTokenizer> GgufBpeTokenizer::from_metadata(
    std::span<const gguf::MetadataEntry> metadata, GgufBpeOptions options) {
    return guarded<GgufBpeTokenizer>([&]() -> Result<GgufBpeTokenizer> {
        const auto& lim = options.limits;
        const auto& token_array = array_value(find_entry(metadata, "tokenizer.ggml.tokens"),
                                              8, lim.max_tokens);
        const auto& merge_array = array_value(find_entry(metadata, "tokenizer.ggml.merges"),
                                              8, lim.max_merges);
        auto texts = string_array(token_array, lim.max_token_bytes, lim.max_vocabulary_bytes);
        std::vector<GgufBpeToken> tokens;
        tokens.reserve(texts.size());
        for (auto& text : texts) tokens.push_back({std::move(text), 1});
        if (const auto* entry = find_entry(metadata, "tokenizer.ggml.token_type")) {
            const auto& types = array_value(entry, 5, lim.max_tokens);
            if (types.count != tokens.size()) invalid("Token type count mismatch");
            std::size_t pos = 0;
            for (auto& token : tokens) {
                const auto value = little_endian(types.bytes, pos, 4);
                if (value < 1 || value > 6) invalid("Invalid GGUF token type");
                token.type = static_cast<std::int32_t>(value);
            }
            if (pos != types.bytes.size()) invalid("Trailing token type data");
        }
        if (const auto* entry = find_entry(metadata, "tokenizer.ggml.unknown_token_id")) {
            const auto* id = std::get_if<std::uint32_t>(&entry->value);
            if (entry->type != 4 || !id) invalid("Invalid unknown token ID metadata");
            if (!options.unknown_id) options.unknown_id = *id;
        }
        auto merge_texts = string_array(merge_array,
            std::numeric_limits<std::size_t>::max(), lim.max_merge_bytes);
        std::vector<GgufBpeMerge> merges;
        merges.reserve(merge_texts.size());
        for (const auto& text : merge_texts) {
            const auto split = text.find(' ');
            if (split == std::string::npos || split == 0 || split + 1 == text.size() ||
                text.find(' ', split + 1) != std::string::npos)
                invalid("GGUF merge must contain exactly two space-separated operands");
            merges.push_back({text.substr(0, split), text.substr(split + 1)});
        }
        return create(tokens, merges, options);
    });
}

Result<std::vector<std::size_t>> GgufBpeTokenizer::encode(std::string_view input) const {
    return guarded<std::vector<std::size_t>>([&] {
        const auto& lim = options_.limits;
        if (input.size() > lim.max_input_bytes) overflow("Tokenizer input exceeds limit");
        struct Node {
            std::size_t id, prev, next;
            bool live, mergeable;
        };
        constexpr auto none = std::numeric_limits<std::size_t>::max();
        std::vector<Node> nodes;
        nodes.reserve(input.size());
        for (unsigned char byte : input) {
            const char ch = static_cast<char>(byte);
            const auto it = normal_.find(std::string_view(&ch, 1));
            std::size_t id;
            bool mergeable = false;
            if (it != normal_.end()) {
                id = it->second;
                mergeable = true;
            } else if (options_.byte_fallback && bytes_[byte]) {
                id = *bytes_[byte];
            } else if (options_.unknown_id) {
                id = *options_.unknown_id;
            } else {
                invalid("Input byte has no token or fallback");
            }
            const auto index = nodes.size();
            if (index) nodes.back().next = index;
            nodes.push_back({id, index ? index - 1 : none, none, true, mergeable});
        }
        // Candidates carry operand IDs so obsolete entries can be discarded.
        struct Candidate {
            std::size_t rank, left, right, left_id, right_id, result;
            bool operator>(const Candidate& other) const noexcept {
                return std::tie(rank, left) > std::tie(other.rank, other.left);
            }
        };
        std::priority_queue<Candidate, std::vector<Candidate>, std::greater<Candidate>> heap;
        auto enqueue = [&](std::size_t left) {
            if (left == none || !nodes[left].live || !nodes[left].mergeable) return;
            const auto right = nodes[left].next;
            if (right == none || !nodes[right].live || !nodes[right].mergeable) return;
            const auto rule = rules_.find({nodes[left].id, nodes[right].id});
            if (rule != rules_.end())
                heap.push({rule->second.rank, left, right, nodes[left].id,
                           nodes[right].id, rule->second.result});
        };
        for (std::size_t i = 0; i < nodes.size(); ++i) enqueue(i);
        std::size_t operations = 0;
        while (!heap.empty()) {
            const auto candidate = heap.top();
            heap.pop();
            auto& left = nodes[candidate.left];
            auto& right = nodes[candidate.right];
            if (!left.live || !right.live || left.next != candidate.right ||
                left.id != candidate.left_id || right.id != candidate.right_id) continue;
            if (operations == lim.max_merge_operations) overflow("Merge operation limit exceeded");
            ++operations;
            left.id = candidate.result;
            left.next = right.next;
            right.live = false;
            if (left.next != none) nodes[left.next].prev = candidate.left;
            enqueue(left.prev);
            enqueue(candidate.left);
        }
        std::vector<std::size_t> result;
        for (const auto& node : nodes) {
            if (!node.live) continue;
            if (result.size() == lim.max_output_tokens) overflow("Token output exceeds limit");
            result.push_back(node.id);
        }
        return result;
    });
}

Result<std::string> GgufBpeTokenizer::decode(std::span<const std::size_t> ids) const {
    return guarded<std::string>([&] {
        if (ids.size() > options_.limits.max_output_tokens) overflow("Token input exceeds limit");
        std::string result;
        std::size_t total = 0;
        for (const auto id : ids) {
            if (id >= tokens_.size()) throw Error{ErrorCode::index, "Token ID out of range"};
            const auto& token = tokens_[id];
            if (token.type == 5) invalid("Cannot decode unused token");
            if (token.type == 6) {
                const int byte = byte_value(token.text);
                if (byte < 0) invalid("Invalid byte token");
                add_bounded(total, 1, options_.limits.max_decoded_bytes, "Decoded output exceeds limit");
                result.push_back(static_cast<char>(byte));
            } else {
                add_bounded(total, token.text.size(), options_.limits.max_decoded_bytes,
                            "Decoded output exceeds limit");
                result.append(token.text);
            }
        }
        return result;
    });
}

} // namespace cx::tensor
