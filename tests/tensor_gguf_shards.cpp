// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/gguf_shards.hpp>
#include "tensor_test.hpp"
#include <bit>
#include <initializer_list>
#include <array>
#include <chrono>
#include <fstream>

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
    bool numbered = true, bool split = true, bool counted = true, bool total = true) {
    Fixture f;
    for (char c : std::string_view("GGUF")) f.bytes.push_back(static_cast<std::byte>(c));
    f.word(3, 4); f.word(1, 8); f.word(split ? unsigned(numbered)+unsigned(counted)+unsigned(total) : 0, 8);
    if (split) {
        if (numbered) f.integer("split.no", number);
        if(counted) f.integer("split.count", count);
        if(total) f.integer("split.tensors.count", tensors);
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
// Actual filesystem consumer; the loader's owned images remain live after
// files vanish. All writes/removals are limited to this fixture directory.
void test_explicit_paths() {
    namespace fs=std::filesystem;
    const auto stamp=std::chrono::steady_clock::now().time_since_epoch().count();
    const auto root=fs::temp_directory_path()/("cx-gguf-shard-fixture-"+std::to_string(stamp));
    REQUIRE(fs::create_directory(root));
    struct Cleanup{fs::path p;~Cleanup(){std::error_code e;fs::remove_all(p,e);}} cleanup{root};
    const auto a=image("a",13,0,2,2);
    const auto b=image("b",29,1,2,2);
    const auto first=root/"arbitrary-start.gguf",second=root/"arbitrary-end.gguf";
    auto write=[](const fs::path& path,const std::vector<std::byte>& bytes){
        std::ofstream out(path,std::ios::binary);
        out.write(reinterpret_cast<const char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));
        REQUIRE(out.good());
    };
    write(first,a);write(second,b);
    const std::array paths{second,first};
    ShardLimits cap;cap.max_total_bytes=a.size()+b.size();
    auto actual=GgufShards::from_paths(paths,cap);
    REQUIRE(actual && actual->directory().size()==2 && actual->find("a")->shard==0);
    cap.max_total_bytes--;
    auto small=GgufShards::from_paths(paths,cap);
    REQUIRE(!small && small.error().code==ShardErrorCode::limit && small.error().input==1);
    write(second,image("b",29,1,2,2,true,true,false));
    auto incomplete=GgufShards::from_paths(paths);
    REQUIRE(!incomplete && incomplete.error().code==ShardErrorCode::missing_shard && incomplete.error().input==0);
    REQUIRE(fs::remove(first));REQUIRE(fs::remove(second));
    auto gone=GgufShards::from_paths(paths);
    REQUIRE(!gone && gone.error().code==ShardErrorCode::io);
    auto left=actual->load_tensor("a",4),right=actual->load_tensor("b",4);
    REQUIRE(left && right);
    REQUIRE(tensor_test::at(left->view(),{0})==13);
    REQUIRE(tensor_test::at(right->view(),{0})==29);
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

    expect_error({image("a",1,0,2,2),image("b",2,1,2,2,true,true,false)},ShardErrorCode::missing_shard);
    expect_error({image("a",1,0,2,2,true,true,true,false),image("b",2,1,2,2)},ShardErrorCode::tensor_count);
    auto merged=GgufShards::from_images({image("merged",9,0,0,1)});
    REQUIRE(merged);
    auto merged_tensor=merged->load_tensor("merged");
    REQUIRE(merged_tensor && tensor_test::at(merged_tensor->view(),{0})==9);
    test_explicit_paths();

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
