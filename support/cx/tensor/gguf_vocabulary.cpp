// SPDX-License-Identifier: Apache-2.0
#include "gguf_vocabulary.hpp"

#include <bit>
#include <cstring>
#include <limits>
#include <type_traits>
#include <utility>

namespace cx::tensor::gguf {
namespace {

std::uint64_t read_le(const std::vector<std::uint8_t>& bytes, std::size_t& at,
                      unsigned width, bool& valid) {
    if (at > bytes.size() || width > bytes.size() - at) {
        valid = false;
        return 0;
    }
    std::uint64_t value = 0;
    for (unsigned i = 0; i < width; ++i)
        value |= static_cast<std::uint64_t>(bytes[at++]) << (i * 8);
    return value;
}

bool valid_utf8(std::string_view text) {
    std::size_t i = 0;
    while (i < text.size()) {
        const auto c = static_cast<unsigned char>(text[i]);
        if (c < 0x80) { ++i; continue; }
        unsigned n = c >= 0xF0 && c <= 0xF4 ? 4 :
                     c >= 0xE0 && c <= 0xEF ? 3 :
                     c >= 0xC2 && c <= 0xDF ? 2 : 0;
        if (!n || n > text.size() - i) return false;
        std::uint32_t cp = c & (n == 2 ? 0x1F : n == 3 ? 0x0F : 0x07);
        for (unsigned j = 1; j < n; ++j) {
            const auto next = static_cast<unsigned char>(text[i + j]);
            if ((next & 0xC0) != 0x80) return false;
            cp = (cp << 6) | (next & 0x3F);
        }
        if ((n == 2 && cp < 0x80) || (n == 3 && cp < 0x800) ||
            (n == 4 && cp < 0x10000) || cp > 0x10FFFF ||
            (cp >= 0xD800 && cp <= 0xDFFF)) return false;
        i += n;
    }
    return true;
}

const MetadataEntry* find(const Document& document, std::string_view key) {
    for (const auto& entry : document.metadata)
        if (entry.key == key) return &entry;
    return nullptr;
}

Result<std::optional<std::uint32_t>> special_id(const Document& document,
                                                std::string_view key,
                                                std::size_t count) {
    const auto* entry = find(document, key);
    if (!entry) return std::optional<std::uint32_t>{};
    std::uint64_t value = 0;
    if (const auto* v = std::get_if<std::uint32_t>(&entry->value)) value = *v;
    else if (const auto* v = std::get_if<std::uint64_t>(&entry->value)) value = *v;
    else if (const auto* v = std::get_if<std::int32_t>(&entry->value)) {
        if (*v < 0) return std::unexpected(Error{ErrorCode::invalid_data, "GGUF special token id is negative"});
        value = static_cast<std::uint32_t>(*v);
    } else if (const auto* v = std::get_if<std::int64_t>(&entry->value)) {
        if (*v < 0) return std::unexpected(Error{ErrorCode::invalid_data, "GGUF special token id is negative"});
        value = static_cast<std::uint64_t>(*v);
    } else {
        return std::unexpected(Error{ErrorCode::unsupported, "GGUF special token id has an unsupported metadata type"});
    }
    if (value >= count || value > std::numeric_limits<std::uint32_t>::max())
        return std::unexpected(Error{ErrorCode::invalid_data, "GGUF special token id is outside the vocabulary"});
    return std::optional<std::uint32_t>{static_cast<std::uint32_t>(value)};
}

} // namespace

Result<Vocabulary> Vocabulary::from_document(const Document& document, VocabularyLimits limits) {
    Vocabulary output;
    const auto* tokens_entry = find(document, "tokenizer.ggml.tokens");
    if (!tokens_entry) return output;
    const auto* tokens = std::get_if<Array>(&tokens_entry->value);
    if (!tokens) return std::unexpected(Error{ErrorCode::unsupported, "GGUF tokenizer tokens are not encoded as an array"});
    if (tokens->element_type != 8)
        return std::unexpected(Error{ErrorCode::unsupported, "GGUF tokenizer token array elements are not strings"});
    if (tokens->count > limits.max_tokens || tokens->count > std::numeric_limits<std::uint32_t>::max())
        return std::unexpected(Error{ErrorCode::invalid_data, "GGUF vocabulary exceeds its token limit"});

    const auto* scores_entry = find(document, "tokenizer.ggml.scores");
    const auto* types_entry = find(document, "tokenizer.ggml.token_type");
    const Array* scores = scores_entry ? std::get_if<Array>(&scores_entry->value) : nullptr;
    const Array* types = types_entry ? std::get_if<Array>(&types_entry->value) : nullptr;
    if (scores_entry && !scores)
        return std::unexpected(Error{ErrorCode::unsupported, "GGUF tokenizer scores are not an array"});
    if (types_entry && !types)
        return std::unexpected(Error{ErrorCode::unsupported, "GGUF tokenizer token types are not an array"});
    if (scores && (scores->count != tokens->count || (scores->element_type != 6 && scores->element_type != 12)))
        return std::unexpected(Error{ErrorCode::unsupported, "GGUF tokenizer score array has an unsupported type or length"});
    if (types && (types->count != tokens->count || types->element_type < 0 || types->element_type > 5))
        return std::unexpected(Error{ErrorCode::unsupported, "GGUF tokenizer token type array has an unsupported type or length"});

    bool valid = true;
    std::size_t at = 0, total = 0;
    output.records_.reserve(static_cast<std::size_t>(tokens->count));
    for (std::uint64_t i = 0; i < tokens->count; ++i) {
        const auto length = read_le(tokens->bytes, at, 8, valid);
        if (!valid || length > tokens->bytes.size() - at || length > limits.max_token_bytes ||
            length > limits.max_total_token_bytes - total)
            return std::unexpected(Error{ErrorCode::invalid_data, "GGUF vocabulary string array is truncated or exceeds its byte limit"});
        std::string token(reinterpret_cast<const char*>(tokens->bytes.data() + at), static_cast<std::size_t>(length));
        at += static_cast<std::size_t>(length);
        total += static_cast<std::size_t>(length);
        if (!valid_utf8(token))
            return std::unexpected(Error{ErrorCode::invalid_data, "GGUF vocabulary token is not UTF-8"});
        VocabularyRecord record;
        record.token = std::move(token);
        output.ids_.try_emplace(record.token, static_cast<std::uint32_t>(i));
        output.records_.push_back(std::move(record));
    }
    if (at != tokens->bytes.size())
        return std::unexpected(Error{ErrorCode::invalid_data, "GGUF vocabulary string array has trailing bytes"});

    auto decode_numeric = [&](const Array* array, bool is_score) -> Result<void> {
        if (!array) return {};
        std::size_t offset = 0;
        const unsigned width = array->element_type == 0 || array->element_type == 1 ? 1 :
            array->element_type == 2 || array->element_type == 3 ? 2 :
            array->element_type == 4 || array->element_type == 5 || array->element_type == 6 ? 4 : 8;
        if (array->count > std::numeric_limits<std::size_t>::max() / width ||
            array->bytes.size() != static_cast<std::size_t>(array->count) * width)
            return std::unexpected(Error{ErrorCode::invalid_data, "GGUF tokenizer numeric array has invalid storage"});
        for (std::size_t i = 0; i < output.records_.size(); ++i) {
            bool ok = true;
            const auto bits = read_le(array->bytes, offset, width, ok);
            if (!ok) return std::unexpected(Error{ErrorCode::invalid_data, "GGUF tokenizer numeric array is truncated"});
            if (is_score) {
                float value;
                if (array->element_type == 6) value = std::bit_cast<float>(static_cast<std::uint32_t>(bits));
                else value = static_cast<float>(std::bit_cast<double>(bits));
                output.records_[i].score = value;
            } else {
                std::uint32_t value = static_cast<std::uint32_t>(bits);
                if (array->element_type == 1) value = static_cast<std::uint32_t>(static_cast<std::int8_t>(bits));
                if (array->element_type == 3) value = static_cast<std::uint32_t>(static_cast<std::int16_t>(bits));
                if (array->element_type == 5) value = static_cast<std::uint32_t>(static_cast<std::int32_t>(bits));
                output.records_[i].type = value;
            }
        }
        return {};
    };
    auto score_status = decode_numeric(scores, true);
    if (!score_status) return std::unexpected(score_status.error());
    auto type_status = decode_numeric(types, false);
    if (!type_status) return std::unexpected(type_status.error());

    auto bos = special_id(document, "tokenizer.ggml.bos_token_id", output.size());
    if (!bos) return std::unexpected(bos.error());
    auto eos = special_id(document, "tokenizer.ggml.eos_token_id", output.size());
    if (!eos) return std::unexpected(eos.error());
    auto unknown = special_id(document, "tokenizer.ggml.unknown_token_id", output.size());
    if (!unknown) return std::unexpected(unknown.error());
    output.bos_id_ = *bos;
    output.eos_id_ = *eos;
    output.unknown_id_ = *unknown;
    return output;
}

const VocabularyRecord* Vocabulary::record(std::uint32_t id) const noexcept {
    return id < records_.size() ? &records_[id] : nullptr;
}

std::optional<std::uint32_t> Vocabulary::id(std::string_view token) const {
    auto found = ids_.find(std::string(token));
    if (found == ids_.end()) return {};
    return found->second;
}

std::optional<std::string_view> Vocabulary::token(std::uint32_t id) const noexcept {
    if (id >= records_.size()) return {};
    return records_[id].token;
}

} // namespace cx::tensor::gguf
