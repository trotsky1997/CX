// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <variant>
#include <vector>

namespace cx::debug {

enum class MsfErrorCode {
    truncated, bad_signature, invalid_superblock, limit_exceeded,
    invalid_block, invalid_directory, stream_out_of_range, absent_stream
};

struct MsfError {
    MsfErrorCode code;
    std::uint64_t offset; // Physical file offset, or end of input if truncated.
};

struct MsfLimits {
    std::uint32_t max_directory_bytes = 64u * 1024u * 1024u;
    std::uint32_t max_streams = 1u << 20;
    std::uint32_t max_extracted_bytes = 256u * 1024u * 1024u;
};

using MsfStreamResult = std::variant<std::vector<std::byte>, MsfError>;

// Read only the supplied MSF 7.00 bytes. The returned stream owns its data.
// An empty stream succeeds; an absent stream returns absent_stream.
[[nodiscard]] MsfStreamResult extract_msf_stream(
    std::span<const std::byte> file, std::uint32_t stream_index,
    const MsfLimits& limits = {});

// The PDB Info stream maps "/names" to a stream containing C13 file names.
// An absent or unreadable table returns an empty vector.
[[nodiscard]] std::vector<std::byte> read_pdb_global_strings(std::span<const std::byte> file);

} // namespace cx::debug
