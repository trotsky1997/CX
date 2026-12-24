// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "gguf.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace cx::tensor::gguf {

struct VocabularyLimits {
    std::size_t max_tokens = 1ull << 24;
    std::size_t max_token_bytes = 1ull << 20;
    std::size_t max_total_token_bytes = 1ull << 30;
};

struct VocabularyRecord {
    std::string token;
    std::optional<float> score;
    std::optional<std::uint32_t> type;
};

// Owns tokenizer vocabulary records copied from a parsed GGUF document.
class Vocabulary {
    std::vector<VocabularyRecord> records_;
    std::unordered_map<std::string, std::uint32_t> ids_;
    std::optional<std::uint32_t> bos_id_;
    std::optional<std::uint32_t> eos_id_;
    std::optional<std::uint32_t> unknown_id_;

public:
    static Result<Vocabulary> from_document(const Document& document,
                                            VocabularyLimits limits = {});

    std::size_t size() const noexcept { return records_.size(); }
    const VocabularyRecord* record(std::uint32_t id) const noexcept;
    std::optional<std::uint32_t> id(std::string_view token) const;
    std::optional<std::string_view> token(std::uint32_t id) const noexcept;
    std::optional<std::uint32_t> bos_id() const noexcept { return bos_id_; }
    std::optional<std::uint32_t> eos_id() const noexcept { return eos_id_; }
    std::optional<std::uint32_t> unknown_id() const noexcept { return unknown_id_; }
};

} // namespace cx::tensor::gguf
