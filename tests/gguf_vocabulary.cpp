// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/gguf_vocabulary.hpp>

#include <cassert>
#include <cstdint>
#include <string>
#include <vector>

using namespace cx::tensor::gguf;

namespace {
void put64(std::vector<std::uint8_t>& bytes, std::uint64_t value) {
    for (unsigned i = 0; i < 8; ++i) bytes.push_back(static_cast<std::uint8_t>(value >> (i * 8)));
}
Array strings(std::initializer_list<std::string> values) {
    Array result;
    result.element_type = 8;
    result.count = values.size();
    for (const auto& value : values) {
        put64(result.bytes, value.size());
        result.bytes.insert(result.bytes.end(), value.begin(), value.end());
    }
    return result;
}
Array f32s(std::initializer_list<std::uint32_t> values) {
    Array result;
    result.element_type = 6;
    result.count = values.size();
    for (auto value : values)
        for (unsigned i = 0; i < 4; ++i) result.bytes.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
    return result;
}
Array u32s(std::initializer_list<std::uint32_t> values) {
    Array result;
    result.element_type = 4;
    result.count = values.size();
    for (auto value : values)
        for (unsigned i = 0; i < 4; ++i) result.bytes.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
    return result;
}
}

int main() {
    Document document;
    document.metadata = {
        {"tokenizer.ggml.tokens", 9, strings({"<unk>", "hello", " world"})},
        {"tokenizer.ggml.scores", 9, f32s({0xBF800000u, 0, 0x3F000000u})},
        {"tokenizer.ggml.token_type", 9, u32s({2, 1, 1})},
        {"tokenizer.ggml.bos_token_id", 4, std::uint32_t{1}},
        {"tokenizer.ggml.eos_token_id", 4, std::uint32_t{2}},
        {"tokenizer.ggml.unknown_token_id", 4, std::uint32_t{0}}
    };
    auto vocabulary = Vocabulary::from_document(document);
    assert(vocabulary);
    assert(vocabulary->size() == 3);
    assert(vocabulary->id("hello") == 1);
    assert(vocabulary->token(2) == " world");
    assert(vocabulary->record(0)->score == -1.0f);
    assert(vocabulary->record(1)->type == 1);
    assert(vocabulary->bos_id() == 1);
    assert(vocabulary->eos_id() == 2);
    assert(vocabulary->unknown_id() == 0);
    assert(!vocabulary->id("missing"));
    assert(!vocabulary->token(3));

    Document absent;
    auto empty = Vocabulary::from_document(absent);
    assert(empty && empty->size() == 0);
}
