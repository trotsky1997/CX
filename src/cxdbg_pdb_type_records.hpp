// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <variant>
#include <vector>

namespace cx::debug::pdb {

enum class TpiErrorCode { truncated, invalid_header, unsupported_version, invalid_record };

struct TpiError {
    TpiErrorCode code = TpiErrorCode::invalid_header;
    std::size_t offset = 0; // Offset in the supplied TPI stream.
    std::string message;
};

struct TpiHeader {
    std::uint32_t version = 0;
    std::uint32_t header_size = 0;
    std::uint32_t type_index_begin = 0;
    std::uint32_t type_index_end = 0;
    std::uint32_t type_record_bytes = 0;
    std::uint16_t hash_stream_index = 0xffff;
    std::uint16_t hash_aux_stream_index = 0xffff;
    std::uint32_t hash_key_size = 0;
    std::uint32_t num_hash_buckets = 0;
    std::uint32_t hash_value_buffer_offset = 0;
    std::uint32_t hash_value_buffer_length = 0;
    std::uint32_t index_offset_buffer_offset = 0;
    std::uint32_t index_offset_buffer_length = 0;
    std::uint32_t hash_adjustment_buffer_offset = 0;
    std::uint32_t hash_adjustment_buffer_length = 0;
};

struct PointerRecord {
    std::uint32_t type = 0;
    std::uint32_t attributes = 0;
};
struct ModifierRecord {
    std::uint32_t type = 0;
    std::uint16_t attributes = 0;
};
struct ArgListRecord {
    std::vector<std::uint32_t> arguments;
};
struct ProcedureRecord {
    std::uint32_t return_type = 0;
    std::uint8_t calling_convention = 0;
    std::uint8_t attributes = 0;
    std::uint16_t parameter_count = 0;
    std::uint32_t argument_list = 0;
};
struct UnknownRecord {
    std::uint16_t kind = 0;
    // Exact record contents after the length field, including the kind.
    std::vector<std::byte> raw;
};

using TypeRecordValue = std::variant<PointerRecord, ModifierRecord, ArgListRecord,
                                     ProcedureRecord, UnknownRecord>;
struct TypeRecord {
    std::uint32_t type_index = 0;
    std::uint16_t kind = 0;
    TypeRecordValue value;
};
struct TpiStream {
    TpiHeader header;
    std::vector<TypeRecord> records;
};
using TpiResult = std::variant<TpiStream, TpiError>;

// Parses an already supplied CodeView TPI stream. Only the fixed TPI header
// and bounded type-record subrange are read; auxiliary hash streams are not
// followed. Unknown record kinds are preserved byte-for-byte.
[[nodiscard]] TpiResult read_tpi(std::span<const std::byte> bytes);

} // namespace cx::debug::pdb
