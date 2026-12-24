// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "gguf.hpp"
#include "tensor.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx::tensor {

struct GgufBpeToken {
    std::string text;
    // GGUF token types: normal=1, unknown=2, control=3, user=4,
    // unused=5, byte=6. Types other than normal do not participate in merges.
    std::int32_t type = 1;
};

struct GgufBpeMerge {
    std::string left;
    std::string right;
};

struct GgufBpeLimits {
    std::size_t max_tokens = 1u << 20;
    std::size_t max_merges = 1u << 22;
    std::size_t max_token_bytes = 1u << 20;
    std::size_t max_vocabulary_bytes = 256u << 20;
    std::size_t max_merge_bytes = 256u << 20;
    std::size_t max_input_bytes = 16u << 20;
    std::size_t max_output_tokens = 16u << 20;
    std::size_t max_decoded_bytes = 64u << 20;
    std::size_t max_merge_operations = 16u << 20;
};

struct GgufBpeOptions {
    std::optional<std::size_t> unknown_id;
    // Byte tokens have type 6 and spelling <0xHH>. Hex digits may be either case.
    bool byte_fallback = true;
    GgufBpeLimits limits;
};

// Owns all token text, merge rules and lookup tables. Input is a sequence of
// bytes, including NUL. No Unicode normalization, pre-tokenization, special-token
// recognition or GPT-2 byte-to-Unicode transformation is inferred.
class GgufBpeTokenizer {
    using Pair = std::pair<std::size_t, std::size_t>;
    struct Rule { std::size_t rank; std::size_t result; };
    std::vector<GgufBpeToken> tokens_;
    std::map<std::string, std::size_t, std::less<>> normal_;
    std::map<Pair, Rule> rules_;
    std::array<std::optional<std::size_t>, 256> bytes_{};
    GgufBpeOptions options_;

    GgufBpeTokenizer() = default;
public:
    // Merge order is ascending priority. Both operands and their concatenation
    // must be normal vocabulary tokens. Duplicate tokens or rules are errors.
    static Result<GgufBpeTokenizer> create(
        std::span<const GgufBpeToken> tokens,
        std::span<const GgufBpeMerge> merges, GgufBpeOptions options = {});

    // Reads tokenizer.ggml.tokens and tokenizer.ggml.merges string arrays,
    // optional tokenizer.ggml.token_type int32 array and unknown_token_id uint32.
    // An explicitly supplied unknown_id takes precedence over metadata.
    // No tokenizer model name or pre-tokenizer is inferred or asserted.
    static Result<GgufBpeTokenizer> from_metadata(
        std::span<const gguf::MetadataEntry> metadata, GgufBpeOptions options = {});
    static Result<GgufBpeTokenizer> from_document(
        const gguf::Document& document, GgufBpeOptions options = {}) {
        return from_metadata(document.metadata, options);
    }

    std::size_t vocabulary_size() const noexcept { return tokens_.size(); }
    const std::vector<GgufBpeToken>& tokens() const noexcept { return tokens_; }

    // Starts with literal one-byte normal tokens. Missing bytes use byte
    // fallback, then unknown_id, or produce invalid_data. Fallback tokens are
    // barriers to merging. Equal-rank occurrences are merged leftmost first.
    Result<std::vector<std::size_t>> encode(std::string_view input) const;

    // Concatenates token text, converting type-6 tokens to their raw byte.
    // Unknown, control and user tokens are emitted verbatim. Unused tokens and
    // malformed byte tokens are rejected. Output may contain arbitrary bytes.
    Result<std::string> decode(std::span<const std::size_t> ids) const;
};

} // namespace cx::tensor
