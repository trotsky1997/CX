// SPDX-License-Identifier: Apache-2.0
#include "gguf_shards.hpp"
#include <algorithm>
#include <fstream>
#include <optional>
#include <type_traits>

namespace cx::tensor::gguf {
namespace {
using Code = ShardErrorCode;
std::unexpected<ShardError> error(Code code, std::size_t input, std::string detail) {
    return std::unexpected(ShardError{code, input, std::move(detail)});
}

// GGUF producers use several integer widths for split metadata.
std::optional<std::uint64_t> unsigned_value(const MetadataValue& value) {
    return std::visit([](const auto& v) -> std::optional<std::uint64_t> {
        using T = std::decay_t<decltype(v)>;
        if constexpr (std::is_integral_v<T> && !std::is_same_v<T, bool>) {
            if constexpr (std::is_signed_v<T>) if (v < 0) return {};
            return static_cast<std::uint64_t>(v);
        } else return {};
    }, value);
}
struct Split {
    std::optional<std::uint64_t> number, count, tensors;
};
ShardResult<Split> split_metadata(const Document& doc, std::size_t input) {
    Split split;
    for (const auto& entry : doc.metadata) {
        std::optional<std::uint64_t>* field = nullptr;
        if (entry.key == "split.no") field = &split.number;
        else if (entry.key == "split.count") field = &split.count;
        else if (entry.key == "split.tensors.count") field = &split.tensors;
        if (!field) continue;
        auto value = unsigned_value(entry.value);
        if (!value || field->has_value())
            return error(Code::metadata, input, entry.key);
        *field = *value;
    }
    return split;
}
}

ShardResult<GgufShards> GgufShards::from_paths(
    std::span<const std::filesystem::path> paths, ShardLimits limits) {
    if (paths.empty()) return error(Code::empty, 0, "No shard paths supplied");
    if (paths.size() > limits.max_shards) return error(Code::limit, 0, "Too many shards");
    std::vector<std::vector<std::byte>> images;
    std::size_t total = 0;
    for (std::size_t i = 0; i < paths.size(); ++i) {
        std::ifstream file(paths[i], std::ios::binary | std::ios::ate);
        if (!file) return error(Code::io, i, "Cannot open shard");
        const auto end = file.tellg();
        if (end < std::streampos(0)) return error(Code::io, i, "Cannot determine shard size");
        const auto size = static_cast<std::uintmax_t>(static_cast<std::streamoff>(end));
        if (size > limits.file.max_document_bytes || size > limits.max_total_bytes - total ||
            size > static_cast<std::uintmax_t>(std::numeric_limits<std::streamsize>::max()))
            return error(Code::limit, i, "Shard exceeds byte budget");
        std::vector<std::byte> bytes(static_cast<std::size_t>(size));
        file.seekg(0);
        if (!file || (size && !file.read(reinterpret_cast<char*>(bytes.data()),
                                         static_cast<std::streamsize>(size))))
            return error(Code::io, i, "Cannot read shard");
        total += bytes.size();
        images.push_back(std::move(bytes));
    }
    return from_images(std::move(images), limits);
}

ShardResult<GgufShards> GgufShards::from_images(
    std::vector<std::vector<std::byte>> images, ShardLimits limits) {
    if (images.empty()) return error(Code::empty, 0, "No shard images supplied");
    if (images.size() > limits.max_shards) return error(Code::limit, 0, "Too many shards");
    GgufShards result;
    result.pieces_.resize(images.size());
    std::vector<bool> occupied(images.size(), false);
    std::optional<std::uint64_t> declared_tensors;
    std::size_t total_bytes = 0, total_tensors = 0;
    for (std::size_t i = 0; i < images.size(); ++i) {
        auto& bytes = images[i];
        if (bytes.size() > limits.file.max_document_bytes || bytes.size() > limits.max_total_bytes - total_bytes)
            return error(Code::limit, i, "Shard exceeds byte budget");
        total_bytes += bytes.size();
        auto doc = read(cx::Bytes{bytes.data(), bytes.size()}, limits.file);
        if (!doc) return error(Code::parse, i, "Invalid GGUF document");
        auto split = split_metadata(*doc, i);
        if (!split) return std::unexpected(split.error());
        if (images.size() > 1 && !split->count)
            return error(Code::missing_shard, i, "Missing split.count in a multi-shard collection");
        // llama-gguf-split merge deliberately writes split.count=0.
        const bool merged_single = images.size() == 1 && split->count == 0;
        if (split->count && !merged_single && *split->count != images.size())
            return error(Code::missing_shard, i, "split.count differs from supplied shard count");
        if (!split->number && images.size() != 1)
            return error(Code::shard_number, i, "Missing split.no in a multi-shard collection");
        const auto number = split->number.value_or(0);
        if (number >= images.size()) return error(Code::shard_number, i, "split.no is out of range");
        const auto slot = static_cast<std::size_t>(number);
        if (images.size() > 1 && slot == 0 && !split->tensors)
            return error(Code::tensor_count, i, "Missing split.tensors.count in shard zero");
        if (occupied[slot]) return error(Code::duplicate_shard, i, "Duplicate split.no");
        if (split->tensors) {
            if (declared_tensors && *declared_tensors != *split->tensors)
                return error(Code::tensor_count, i, "Inconsistent split.tensors.count");
            declared_tensors = split->tensors;
        }
        if (doc->tensors.size() > limits.max_total_tensors - total_tensors)
            return error(Code::limit, i, "Aggregate tensor count exceeds limit");
        total_tensors += doc->tensors.size();
        occupied[slot] = true;
        result.pieces_[slot] = Piece{std::move(bytes), std::move(*doc)};
    }
    if (std::find(occupied.begin(), occupied.end(), false) != occupied.end())
        return error(Code::missing_shard, 0, "Missing declared shard number");
    if (declared_tensors && *declared_tensors != total_tensors)
        return error(Code::tensor_count, 0, "split.tensors.count differs from actual tensor count");

    result.directory_.reserve(total_tensors);
    for (std::size_t s = 0; s < result.pieces_.size(); ++s) {
        const auto& tensors = result.pieces_[s].document.tensors;
        for (std::size_t t = 0; t < tensors.size(); ++t)
            result.directory_.push_back({tensors[t].name, s, t});
    }
    std::sort(result.directory_.begin(), result.directory_.end(),
              [](const ShardTensor& a, const ShardTensor& b) { return a.name < b.name; });
    for (std::size_t i = 1; i < result.directory_.size(); ++i)
        if (result.directory_[i-1].name == result.directory_[i].name)
            return error(Code::duplicate_tensor, result.directory_[i].shard, result.directory_[i].name);
    return result;
}

const ShardTensor* GgufShards::find(std::string_view name) const noexcept {
    auto it = std::lower_bound(directory_.begin(), directory_.end(), name,
        [](const ShardTensor& entry, std::string_view key) { return entry.name < key; });
    return it != directory_.end() && it->name == name ? &*it : nullptr;
}

const Document* GgufShards::document(std::size_t shard) const noexcept {
    return shard < pieces_.size() ? &pieces_[shard].document : nullptr;
}

ShardResult<Tensor> GgufShards::load_tensor(std::string_view name, std::size_t max_bytes) const {
    const auto* entry = find(name);
    if (!entry) return error(Code::missing_tensor, 0, std::string(name));
    const auto& piece = pieces_[entry->shard];
    auto tensor = gguf::load_tensor(piece.document, piece.view(), name, max_bytes);
    if (!tensor) return error(Code::load, entry->shard, std::string(name));
    return std::move(*tensor);
}

} // namespace cx::tensor::gguf
