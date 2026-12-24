// SPDX-License-Identifier: Apache-2.0
#include "cxdbg_pdb_msf.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <string_view>

namespace cx::debug {
namespace {

constexpr std::array<unsigned char, 32> signature = {
    'M','i','c','r','o','s','o','f','t',' ','C','/','C','+', '+',' ',
    'M','S','F',' ','7','.','0','0','\r','\n',0x1a,'D','S',0,0,0
};

// Call only after checking that four bytes are available.
std::uint32_t read_u32(std::span<const std::byte> bytes, std::size_t pos) {
    std::uint32_t value = 0;
    for (unsigned i = 0; i < 4; ++i)
        value |= std::uint32_t(std::to_integer<unsigned char>(bytes[pos + i])) << (8 * i);
    return value;
}

std::uint64_t blocks_for(std::uint32_t size, std::uint32_t block_size) {
    return (std::uint64_t(size) + block_size - 1) / block_size;
}

} // namespace

MsfStreamResult extract_msf_stream(std::span<const std::byte> file,
                                   std::uint32_t stream_index,
                                   const MsfLimits& limits) {
    using E = MsfErrorCode;
    if (file.size() < signature.size())
        return MsfError{E::truncated, file.size()};
    for (std::size_t i = 0; i < signature.size(); ++i)
        if (std::to_integer<unsigned char>(file[i]) != signature[i])
            return MsfError{E::bad_signature, i};
    if (file.size() < 56)
        return MsfError{E::truncated, file.size()};

    const auto block_size = read_u32(file, 32);
    const auto block_count = read_u32(file, 40);
    const auto directory_size = read_u32(file, 44);
    const auto map_block = read_u32(file, 52);
    if (block_size < 512 || block_size > 65536 || (block_size & (block_size - 1)))
        return MsfError{E::invalid_superblock, 32};
    if (!block_count || (file.size() / block_size + (file.size() % block_size != 0)) != block_count)
        return MsfError{E::invalid_superblock, 40};
    if (directory_size < 4 || directory_size % 4)
        return MsfError{E::invalid_superblock, 44};
    if (directory_size > limits.max_directory_bytes)
        return MsfError{E::limit_exceeded, 44};
    const auto directory_blocks = blocks_for(directory_size, block_size);
    // MSF 7 stores the directory block-number array in one block.
    if (directory_blocks * 4 > block_size)
        return MsfError{E::invalid_superblock, 44};
    if (map_block >= block_count)
        return MsfError{E::invalid_block, 52};

    const auto map_offset = std::uint64_t(map_block) * block_size;
    if (map_offset > file.size() || directory_blocks * 4 > file.size() - map_offset)
        return MsfError{E::truncated, file.size()};

    std::vector<std::uint32_t> dir_blocks;
    dir_blocks.reserve(static_cast<std::size_t>(directory_blocks));
    std::vector<std::byte> directory;
    directory.reserve(directory_size);
    for (std::uint64_t i = 0; i < directory_blocks; ++i) {
        const auto entry = map_offset + i * 4;
        const auto block = read_u32(file, static_cast<std::size_t>(entry));
        if (block >= block_count)
            return MsfError{E::invalid_block, entry};
        const auto offset = std::uint64_t(block) * block_size;
        const auto count = std::min<std::uint64_t>(block_size, directory_size - directory.size());
        if (offset > file.size() || count > file.size() - offset)
            return MsfError{E::truncated, file.size()};
        dir_blocks.push_back(block);
        auto part = file.subspan(static_cast<std::size_t>(offset), static_cast<std::size_t>(count));
        directory.insert(directory.end(), part.begin(), part.end());
    }
    const auto physical = [&](std::size_t pos) -> std::uint64_t {
        if (pos >= directory.size()) return file.size();
        return std::uint64_t(dir_blocks[pos / block_size]) * block_size + pos % block_size;
    };
    const auto streams = read_u32(directory, 0);
    if (streams > limits.max_streams)
        return MsfError{E::limit_exceeded, physical(0)};
    if (std::uint64_t(streams) * 4 > directory.size() - 4)
        return MsfError{E::invalid_directory, physical(0)};
    if (stream_index >= streams)
        return MsfError{E::stream_out_of_range, physical(0)};

    constexpr auto absent = std::numeric_limits<std::uint32_t>::max();
    std::size_t cursor = 4 + std::size_t(streams) * 4;
    std::uint32_t selected_size = 0;
    std::size_t selected_blocks = 0;
    bool selected_absent = false;
    for (std::uint32_t s = 0; s < streams; ++s) {
        const auto size = read_u32(directory, 4 + std::size_t(s) * 4);
        if (s == stream_index) {
            selected_absent = size == absent;
            selected_size = selected_absent ? 0 : size;
            selected_blocks = cursor;
        }
        const auto count = size == absent ? 0 : blocks_for(size, block_size);
        if (count * 4 > directory.size() - cursor)
            return MsfError{E::invalid_directory, physical(cursor)};
        for (std::uint64_t j = 0; j < count; ++j) {
            const auto entry = cursor + static_cast<std::size_t>(j * 4);
            const auto block = read_u32(directory, entry);
            if (block >= block_count)
                return MsfError{E::invalid_block, physical(entry)};
            const auto offset = std::uint64_t(block) * block_size;
            const auto needed = std::min<std::uint64_t>(block_size, std::uint64_t(size) - j * block_size);
            if (offset > file.size() || needed > file.size() - offset)
                return MsfError{E::truncated, file.size()};
        }
        cursor += static_cast<std::size_t>(count * 4);
    }
    if (cursor != directory.size())
        return MsfError{E::invalid_directory, physical(cursor)};
    if (selected_absent)
        return MsfError{E::absent_stream, physical(4 + std::size_t(stream_index) * 4)};
    if (selected_size > limits.max_extracted_bytes)
        return MsfError{E::limit_exceeded, physical(4 + std::size_t(stream_index) * 4)};

    std::vector<std::byte> result;
    result.reserve(selected_size);
    for (std::size_t i = 0; result.size() < selected_size; ++i) {
        const auto block = read_u32(directory, selected_blocks + i * 4);
        const auto offset = std::size_t(std::uint64_t(block) * block_size);
        const auto count = std::min<std::size_t>(block_size, selected_size - result.size());
        auto part = file.subspan(offset, count);
        result.insert(result.end(), part.begin(), part.end());
    }
    return result;
}

std::vector<std::byte> read_pdb_global_strings(std::span<const std::byte> file) {
    constexpr std::uint32_t max_stream_bytes = 64 * 1024 * 1024;
    constexpr std::size_t info_header_bytes = 28;
    constexpr std::size_t names_header_bytes = 12;
    auto info_result = extract_msf_stream(file, 1, {.max_extracted_bytes = max_stream_bytes});
    const auto* info = std::get_if<std::vector<std::byte>>(&info_result);
    if (!info || info->size() < info_header_bytes + 4) return {};
    std::size_t pos = info_header_bytes;
    const auto next_u32 = [&](std::uint32_t& value) {
        if (info->size() - pos < 4) return false;
        value = read_u32(*info, pos);
        pos += 4;
        return true;
    };

    std::uint32_t key_bytes = 0;
    if (!next_u32(key_bytes) || key_bytes > info->size() - pos) return {};
    const auto keys = std::span<const std::byte>(*info).subspan(pos, key_bytes);
    pos += key_bytes;

    std::uint32_t entries = 0;
    std::uint32_t capacity = 0;
    if (!next_u32(entries) || !next_u32(capacity) || entries > capacity) return {};
    // The two serialized bit vectors precede the key-offset and stream-index pairs.
    for (int vector = 0; vector < 2; ++vector) {
        std::uint32_t words = 0;
        if (!next_u32(words) || words > (info->size() - pos) / 4) return {};
        pos += std::size_t(words) * 4;
    }
    if (entries > (info->size() - pos) / 8) return {};
    constexpr std::string_view name = "/names";
    for (std::uint32_t i = 0; i < entries; ++i) {
        const auto key = read_u32(*info, pos);
        const auto stream_index = read_u32(*info, pos + 4);
        pos += 8;
        if (key >= keys.size() || name.size() >= keys.size() - key) continue;
        const auto* key_data = reinterpret_cast<const char*>(keys.data() + key);
        if (std::string_view(key_data, name.size()) != name || key_data[name.size()] != '\0') continue;

        auto names_result = extract_msf_stream(file, stream_index, {.max_extracted_bytes = max_stream_bytes});
        const auto* names = std::get_if<std::vector<std::byte>>(&names_result);
        if (!names || names->size() < names_header_bytes || read_u32(*names, 0) != 0xeffeeffe) return {};
        const auto version = read_u32(*names, 4);
        const auto bytes = read_u32(*names, 8);
        if ((version != 1 && version != 2) || bytes > names->size() - names_header_bytes) return {};
        const auto begin = names->begin() + names_header_bytes;
        return {begin, begin + bytes};
    }
    return {};
}

} // namespace cx::debug
