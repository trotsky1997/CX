// SPDX-License-Identifier: Apache-2.0
#include "cxdbg_pdb_type_records.hpp"

#include <limits>

namespace cx::debug::pdb {
namespace {
constexpr std::size_t kTpiHeaderSize = 56;
constexpr std::uint32_t kTpiVersionMin = 19950410;
constexpr std::uint32_t kTpiVersionMax = 20040203;
constexpr std::uint16_t LF_MODIFIER = 0x1001;
constexpr std::uint16_t LF_POINTER = 0x1002;
constexpr std::uint16_t LF_PROCEDURE = 0x1008;
constexpr std::uint16_t LF_ARGLIST = 0x1201;

std::uint16_t u16(std::span<const std::byte> b, std::size_t p) {
    return std::uint16_t(std::to_integer<unsigned char>(b[p])) |
           (std::uint16_t(std::to_integer<unsigned char>(b[p + 1])) << 8);
}
std::uint32_t u32(std::span<const std::byte> b, std::size_t p) {
    return std::uint32_t(u16(b, p)) | (std::uint32_t(u16(b, p + 2)) << 16);
}
TpiError err(TpiErrorCode c, std::size_t p, const char* m) { return {c, p, m}; }
}

TpiResult read_tpi(std::span<const std::byte> bytes) {
    if (bytes.size() < kTpiHeaderSize)
        return err(TpiErrorCode::truncated, bytes.size(), "truncated TPI header");
    TpiHeader h;
    h.version = u32(bytes, 0); h.header_size = u32(bytes, 4);
    h.type_index_begin = u32(bytes, 8); h.type_index_end = u32(bytes, 12);
    h.type_record_bytes = u32(bytes, 16); h.hash_stream_index = u16(bytes, 20);
    h.hash_aux_stream_index = u16(bytes, 22); h.hash_key_size = u32(bytes, 24);
    h.num_hash_buckets = u32(bytes, 28); h.hash_value_buffer_offset = u32(bytes, 32);
    h.hash_value_buffer_length = u32(bytes, 36); h.index_offset_buffer_offset = u32(bytes, 40);
    h.index_offset_buffer_length = u32(bytes, 44); h.hash_adjustment_buffer_offset = u32(bytes, 48);
    h.hash_adjustment_buffer_length = u32(bytes, 52);
    if (h.version < kTpiVersionMin || h.version > kTpiVersionMax)
        return err(TpiErrorCode::unsupported_version, 0, "unsupported TPI version");
    if (h.header_size < kTpiHeaderSize || h.header_size > bytes.size() ||
        h.type_index_end < h.type_index_begin ||
        std::uint64_t(h.header_size) + h.type_record_bytes > bytes.size())
        return err(TpiErrorCode::invalid_header, 4, "invalid TPI header bounds");

    TpiStream result; result.header = h;
    const std::size_t begin = h.header_size;
    const std::size_t end = begin + h.type_record_bytes;
    std::size_t pos = begin;
    std::uint64_t expected = h.type_index_begin;
    while (pos < end) {
        if (end - pos < 2) return err(TpiErrorCode::truncated, pos, "truncated type record length");
        const std::uint16_t length = u16(bytes, pos);
        if (length < 2 || std::size_t(length) > end - pos - 2)
            return err(TpiErrorCode::invalid_record, pos, "type record exceeds TPI record area");
        const std::size_t body = pos + 2, record_end = body + length;
        const std::uint16_t kind = u16(bytes, body);
        const auto rec = bytes.subspan(body, length);
        TypeRecord out; out.kind = kind;
        if (expected > std::numeric_limits<std::uint32_t>::max())
            return err(TpiErrorCode::invalid_header, 8, "type index range overflows");
        out.type_index = static_cast<std::uint32_t>(expected++);
        if (kind == LF_POINTER) {
            if (length != 10) return err(TpiErrorCode::invalid_record, body, "invalid LF_POINTER size");
            out.value = PointerRecord{u32(rec, 2), u32(rec, 6)};
        } else if (kind == LF_MODIFIER) {
            const bool padded = length == 10 && rec[8] == std::byte{0xf2} && rec[9] == std::byte{0xf1};
            if (length != 8 && !padded) return err(TpiErrorCode::invalid_record, body, "invalid LF_MODIFIER size or padding");
            out.value = ModifierRecord{u32(rec, 2), u16(rec, 6)};
        } else if (kind == LF_ARGLIST) {
            if (length < 6) return err(TpiErrorCode::invalid_record, body, "short LF_ARGLIST");
            const std::uint32_t count = u32(rec, 2);
            if (std::uint64_t(count) * 4 + 6 != length)
                return err(TpiErrorCode::invalid_record, body + 2, "LF_ARGLIST count does not match record size");
            ArgListRecord args; args.arguments.reserve(count);
            for (std::uint32_t i = 0; i < count; ++i) args.arguments.push_back(u32(rec, 6 + std::size_t(i) * 4));
            out.value = std::move(args);
        } else if (kind == LF_PROCEDURE) {
            if (length != 14) return err(TpiErrorCode::invalid_record, body, "invalid LF_PROCEDURE size");
            out.value = ProcedureRecord{u32(rec, 2), std::to_integer<std::uint8_t>(rec[6]),
                std::to_integer<std::uint8_t>(rec[7]), u16(rec, 8), u32(rec, 10)};
        } else {
            UnknownRecord unknown; unknown.kind = kind;
            unknown.raw.assign(rec.begin(), rec.end()); out.value = std::move(unknown);
        }
        result.records.push_back(std::move(out));
        pos = record_end;
    }
    if (expected != h.type_index_end)
        return err(TpiErrorCode::invalid_header, 12, "type index range does not match record count");
    return result;
}
} // namespace cx::debug::pdb
