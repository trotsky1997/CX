// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/gguf_shards.hpp>
#include "tensor_test.hpp"
#include <bit>
#include <initializer_list>

using namespace cx::tensor;
using namespace cx::tensor::gguf;

namespace {
struct Fixture {
    std::vector<std::byte> bytes;
    void word(std::uint64_t value, unsigned width) {
        for (unsigned i = 0; i < width; ++i)
            bytes.push_back(static_cast<std::byte>((value >> (8*i)) & 255));
    }
    void text(std::string_view value) {
        word(value.size(), 8);
        for (unsigned char c : value) bytes.push_back(static_cast<std::byte>(c));
    }
    void integer(std::string_view key, std::uint32_t value) {
        text(key); word(4, 4); word(value, 4);
    }
};

std::vector<std::byte> image(std::string_view name, float value,
    std::uint32_t number, std::uint32_t count, std::uint32_t tensors,
    bool numbered = true, bool split = true) {
    Fixture f;
    for (char c : std::string_view("GGUF")) f.bytes.push_back(static_cast<std::byte>(c));
    f.word(3, 4); f.word(1, 8); f.word(split ? (numbered ? 3 : 2) : 0, 8);
    if (split) {
        if (numbered) f.integer("split.no", number);
        f.integer("split.count", count);
        f.integer("split.tensors.count", tensors);
    }
    f.text(name); f.word(1, 4); f.word(1, 8); f.word(0, 4); f.word(0, 8);
    while (f.bytes.size() % 32) f.word(0, 1);
    f.word(std::bit_cast<std::uint32_t>(value), 4);
    return std::move(f.bytes);
}
using Images = std::vector<std::vector<std::byte>>;
void expect_error(Images images, ShardErrorCode code) {
    auto result = GgufShards::from_images(std::move(images));
    REQUIRE(!result);
    REQUIRE(result.error().code == code);
}
}

int main() {
    auto shards = GgufShards::from_images(Images{
        image("alpha", 2, 1, 2, 2), image("zeta", 1, 0, 2, 2)});
    REQUIRE(shards);
    REQUIRE(shards->shard_count() == 2);
    REQUIRE(shards->directory().size() == 2);
    REQUIRE(shards->directory()[0].name == "alpha");
    REQUIRE(shards->find("alpha")->shard == 1);
    REQUIRE(shards->find("zeta")->shard == 0);
    REQUIRE(!shards->find("absent"));
    REQUIRE(shards->document(1)->tensors[0].name == "alpha");
    REQUIRE(!shards->document(2));
    auto tensor = shards->load_tensor("alpha");
    REQUIRE(tensor);
    REQUIRE(tensor_test::at(tensor->view(), {0}) == 2);
    auto missing = shards->load_tensor("absent");
    REQUIRE(!missing);
    REQUIRE(missing.error().code == ShardErrorCode::missing_tensor);
    REQUIRE(!shards->load_tensor("alpha", 0));

    expect_error({}, ShardErrorCode::empty);
    expect_error({image("a", 1, 0, 2, 2)}, ShardErrorCode::missing_shard);
    expect_error({image("a", 1, 0, 2, 2), image("b", 2, 0, 2, 2)}, ShardErrorCode::duplicate_shard);
    expect_error({image("a", 1, 0, 2, 2), image("b", 2, 2, 2, 2)}, ShardErrorCode::shard_number);
    expect_error({image("a", 1, 0, 2, 2), image("b", 2, 1, 2, 2, false)}, ShardErrorCode::shard_number);
    expect_error({image("a", 1, 0, 2, 2), image("a", 2, 1, 2, 2)}, ShardErrorCode::duplicate_tensor);
    expect_error({image("a", 1, 0, 2, 2), image("b", 2, 1, 2, 3)}, ShardErrorCode::tensor_count);
    expect_error({image("a", 1, 0, 1, 3)}, ShardErrorCode::tensor_count);
    auto truncated = image("a", 1, 0, 1, 1);
    truncated.pop_back();
    expect_error({std::move(truncated)}, ShardErrorCode::parse);

    auto single = GgufShards::from_images({image("solo", 4, 0, 0, 0, false, false)});
    REQUIRE(single);
    auto solo = single->load_tensor("solo");
    REQUIRE(solo);
    REQUIRE(tensor_test::at(solo->view(), {0}) == 4);

    ShardLimits limits;
    limits.max_total_tensors = 1;
    auto limited = GgufShards::from_images({image("a", 1, 0, 2, 2), image("b", 2, 1, 2, 2)}, limits);
    REQUIRE(!limited);
    REQUIRE(limited.error().code == ShardErrorCode::limit);
    limits.max_total_tensors = 2;
    limits.max_total_bytes = 1;
    auto bytes_limited = GgufShards::from_images({image("a", 1, 0, 1, 1)}, limits);
    REQUIRE(!bytes_limited);
    REQUIRE(bytes_limited.error().code == ShardErrorCode::limit);
}
