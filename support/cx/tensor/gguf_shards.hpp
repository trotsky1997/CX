// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "gguf.hpp"
#include <expected>
#include <filesystem>
#include <limits>
#include <span>
#include <utility>

namespace cx::tensor::gguf {

enum class ShardErrorCode {
    empty, limit, io, parse, metadata, shard_number, duplicate_shard,
    missing_shard, tensor_count, duplicate_tensor, missing_tensor, load
};

struct ShardError {
    ShardErrorCode code;
    std::size_t input = std::numeric_limits<std::size_t>::max();
    std::string detail;
};

template<class T> using ShardResult = std::expected<T, ShardError>;

struct ShardLimits {
    Limits file;
    std::size_t max_shards = 1024;
    std::size_t max_total_bytes = 1ull << 30;
    std::size_t max_total_tensors = 1ull << 20;
};

struct ShardTensor {
    std::string name;
    std::size_t shard = 0;       // Declared split.no, or zero for a single file.
    std::size_t tensor = 0;      // Index in the shard's original directory.
};

class GgufShards {
    struct Piece {
        std::vector<std::byte> bytes;
        Document document;
        cx::Bytes view() const noexcept { return {bytes.data(), bytes.size()}; }
    };
    std::vector<Piece> pieces_;
    std::vector<ShardTensor> directory_;
    GgufShards() = default;
public:
    GgufShards(const GgufShards&) = delete;
    GgufShards& operator=(const GgufShards&) = delete;
    GgufShards(GgufShards&&) noexcept = default;
    GgufShards& operator=(GgufShards&&) noexcept = default;

    // Only the supplied paths are opened. Each image is owned by the collection.
    static ShardResult<GgufShards> from_paths(
        std::span<const std::filesystem::path> paths, ShardLimits limits = {});
    static ShardResult<GgufShards> from_images(
        std::vector<std::vector<std::byte>> images, ShardLimits limits = {});

    std::size_t shard_count() const noexcept { return pieces_.size(); }
    // Sorted by original tensor name. Returned views live until move or destruction.
    std::span<const ShardTensor> directory() const noexcept { return directory_; }
    const ShardTensor* find(std::string_view name) const noexcept;
    const Document* document(std::size_t shard) const noexcept;
    ShardResult<Tensor> load_tensor(std::string_view name,
                                    std::size_t max_bytes = default_max_bytes) const;
};

} // namespace cx::tensor::gguf
