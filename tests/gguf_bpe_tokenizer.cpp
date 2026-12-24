// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/gguf_bpe_tokenizer.hpp>

#include <cassert>
#include <cstdint>
#include <string>
#include <utility>
#include <variant>
#include <vector>

using namespace cx::tensor;

namespace {

using Ids = std::vector<std::size_t>;

void append_u64(std::vector<std::uint8_t>& bytes, std::uint64_t value) {
    for (unsigned i = 0; i < 8; ++i)
        bytes.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
}

void append_u32(std::vector<std::uint8_t>& bytes, std::uint32_t value) {
    for (unsigned i = 0; i < 4; ++i)
        bytes.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
}

gguf::MetadataEntry strings(std::string key, const std::vector<std::string>& values) {
    gguf::Array array;
    array.element_type = 8;
    array.count = values.size();
    for (const auto& value : values) {
        append_u64(array.bytes, value.size());
        for (unsigned char c : value) array.bytes.push_back(c);
    }
    return {std::move(key), 9, std::move(array)};
}

void test_merges_and_ownership() {
    std::vector<GgufBpeToken> tokens = {
        {"a"}, {"b"}, {"c"}, {"ab"}, {"bc"}, {"abc"}, {"aa"}, {"aaaa"}
    };
    std::vector<GgufBpeMerge> merges = {{"b", "c"}, {"a", "b"}, {"a", "bc"},
                                       {"a", "a"}, {"aa", "aa"}};
    auto tokenizer = GgufBpeTokenizer::create(tokens, merges);
    assert(tokenizer);
    tokens.clear();
    merges.clear();
    auto encoded = tokenizer->encode("abc");
    assert(encoded && *encoded == Ids{5});
    auto decoded = tokenizer->decode(*encoded);
    assert(decoded && *decoded == "abc");
    encoded = tokenizer->encode("aaaaa");
    assert(encoded && (*encoded == Ids{7, 0}));
    encoded = tokenizer->encode("");
    assert(encoded && encoded->empty());
    decoded = tokenizer->decode(*encoded);
    assert(decoded && decoded->empty());
}

void test_fallback_and_errors() {
    const std::vector<GgufBpeToken> tokens = {
        {"a", 1}, {"<unk>", 2}, {"<0x00>", 6}, {"<0xFF>", 6},
        {"<control>", 3}, {"unused", 5}
    };
    GgufBpeOptions options;
    options.unknown_id = 1;
    auto tokenizer = GgufBpeTokenizer::create(tokens, {}, options);
    assert(tokenizer);
    const std::string input("a\0\xffz", 4);
    auto encoded = tokenizer->encode(input);
    assert(encoded && (*encoded == Ids{0, 2, 3, 1}));
    auto decoded = tokenizer->decode(*encoded);
    assert(decoded && *decoded == std::string("a\0\xff<unk>", 8));
    decoded = tokenizer->decode(Ids{4});
    assert(decoded && *decoded == "<control>");
    assert(!tokenizer->decode(Ids{5}));
    auto bad_id = tokenizer->decode(Ids{99});
    assert(!bad_id && bad_id.error().code == ErrorCode::index);
    options.byte_fallback = false;
    tokenizer = GgufBpeTokenizer::create(tokens, {}, options);
    assert(tokenizer);
    encoded = tokenizer->encode(input);
    assert(encoded && (*encoded == Ids{0, 1, 1, 1}));
    tokenizer = GgufBpeTokenizer::create(tokens, {});
    assert(tokenizer);
    encoded = tokenizer->encode("z");
    assert(!encoded && encoded.error().code == ErrorCode::invalid_data);
}

void test_limits() {
    const std::vector<GgufBpeToken> tokens = {{"a"}, {"aa"}};
    const std::vector<GgufBpeMerge> merges = {{"a", "a"}};
    GgufBpeOptions options;
    options.limits.max_input_bytes = 3;
    options.limits.max_merge_operations = 0;
    options.limits.max_decoded_bytes = 1;
    auto tokenizer = GgufBpeTokenizer::create(tokens, merges, options);
    assert(tokenizer);
    auto encoded = tokenizer->encode("aaaa");
    assert(!encoded && encoded.error().code == ErrorCode::overflow);
    encoded = tokenizer->encode("aa");
    assert(!encoded && encoded.error().code == ErrorCode::overflow);
    auto decoded = tokenizer->decode(Ids{1});
    assert(!decoded && decoded.error().code == ErrorCode::overflow);
    options.limits.max_tokens = 1;
    assert(!GgufBpeTokenizer::create(tokens, merges, options));
    options = {};
    options.limits.max_output_tokens = 1;
    tokenizer = GgufBpeTokenizer::create(tokens, {}, options);
    assert(tokenizer);
    assert(!tokenizer->encode("aa"));
    assert(!tokenizer->decode(Ids{0, 0}));
}

void test_invalid_vocabulary() {
    assert(!GgufBpeTokenizer::create({}, {}));
    assert(!GgufBpeTokenizer::create(std::vector<GgufBpeToken>{{"a"}, {"a"}}, {}));
    assert(!GgufBpeTokenizer::create(std::vector<GgufBpeToken>{{"<0xGG>", 6}}, {}));
    assert(!GgufBpeTokenizer::create(std::vector<GgufBpeToken>{{"<0xFF>", 6},
                                                               {"<0xff>", 6}}, {}));
    const std::vector<GgufBpeToken> tokens = {{"a"}, {"b"}, {"ab"}};
    assert(!GgufBpeTokenizer::create(tokens, std::vector<GgufBpeMerge>{{"b", "a"}}));
    assert(!GgufBpeTokenizer::create(tokens, std::vector<GgufBpeMerge>{{"a", "b"}, {"a", "b"}}));
    GgufBpeOptions options;
    options.unknown_id = 0;
    assert(!GgufBpeTokenizer::create(tokens, {}, options));
}

void test_metadata() {
    gguf::Document document;
    document.metadata.push_back(strings("tokenizer.ggml.tokens", {"a", "b", "ab", "<unk>"}));
    document.metadata.push_back(strings("tokenizer.ggml.merges", {"a b"}));
    gguf::Array types;
    types.element_type = 5;
    types.count = 4;
    for (std::uint32_t type : {1u, 1u, 1u, 2u}) append_u32(types.bytes, type);
    document.metadata.push_back({"tokenizer.ggml.token_type", 9, types});
    document.metadata.push_back({"tokenizer.ggml.unknown_token_id", 4, std::uint32_t(3)});
    auto tokenizer = GgufBpeTokenizer::from_document(document);
    assert(tokenizer && tokenizer->vocabulary_size() == 4);
    document.metadata.clear();
    auto encoded = tokenizer->encode("ab!");
    assert(encoded && (*encoded == Ids{2, 3}));

    std::vector<gguf::MetadataEntry> metadata;
    metadata.push_back(strings("tokenizer.ggml.tokens", {"a", "b", "ab"}));
    metadata.push_back(strings("tokenizer.ggml.merges", {"a b"}));
    assert(GgufBpeTokenizer::from_metadata(metadata));
    auto& array = std::get<gguf::Array>(metadata[0].value);
    array.bytes.pop_back();
    assert(!GgufBpeTokenizer::from_metadata(metadata));
    metadata[0] = strings("tokenizer.ggml.tokens", {"a", "b", "ab"});
    metadata[1] = strings("tokenizer.ggml.merges", {"a b c"});
    assert(!GgufBpeTokenizer::from_metadata(metadata));
    metadata[1] = strings("tokenizer.ggml.merges", {"a b"});
    metadata.push_back(metadata[0]);
    assert(!GgufBpeTokenizer::from_metadata(metadata));
    metadata.pop_back();
    metadata.push_back({"tokenizer.ggml.token_type", 9, types});
    assert(!GgufBpeTokenizer::from_metadata(metadata));
}

} // namespace

int main() {
    test_merges_and_ownership();
    test_fallback_and_errors();
    test_limits();
    test_invalid_vocabulary();
    test_metadata();
}
