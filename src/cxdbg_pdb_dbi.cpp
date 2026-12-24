// SPDX-License-Identifier: Apache-2.0
#include "cxdbg_pdb_dbi.hpp"

#include <limits>
#include <utility>

namespace cx::debug::pdb {
namespace {

std::uint16_t u16(const std::uint8_t* p) {
    return static_cast<std::uint16_t>(p[0] | (std::uint16_t(p[1]) << 8));
}

std::uint32_t u32(const std::uint8_t* p) {
    return std::uint32_t(p[0]) | (std::uint32_t(p[1]) << 8) |
           (std::uint32_t(p[2]) << 16) | (std::uint32_t(p[3]) << 24);
}

std::int32_t i32(const std::uint8_t* p) {
    const auto v = u32(p);
    if (v <= std::uint32_t(std::numeric_limits<std::int32_t>::max()))
        return static_cast<std::int32_t>(v);
    return static_cast<std::int32_t>(std::int64_t(v) - (std::int64_t(1) << 32));
}

std::optional<std::uint16_t> stream_index(const std::uint8_t* p) {
    const auto v = u16(p);
    if (v == 0xffff) return std::nullopt;
    return v;
}

bool read_name(const std::uint8_t* bytes, std::size_t& pos,
               std::size_t end, std::string& name) {
    const auto start = pos;
    while (pos < end && bytes[pos] != 0) ++pos;
    if (pos == end) return false;
    name.assign(reinterpret_cast<const char*>(bytes + start), pos - start);
    ++pos;
    return true;
}

} // namespace

DbiResult read_dbi(const std::uint8_t* bytes, std::size_t size) {
    DbiResult result;
    auto fail = [&](std::size_t offset, const char* message) {
        result.error_offset = offset;
        result.error = message;
        return result;
    };
    if (!bytes || size < 64) return fail(0, "Truncated DBI header");
    if (u32(bytes) != 0xffffffffu) return fail(0, "Invalid DBI signature");

    DbiHeader h;
    h.version = u32(bytes + 4);
    h.age = u32(bytes + 8);
    h.global_stream = stream_index(bytes + 12);
    h.build = u16(bytes + 14);
    h.public_stream = stream_index(bytes + 16);
    h.pdb_dll_version = u16(bytes + 18);
    h.symbol_record_stream = stream_index(bytes + 20);
    h.pdb_dll_rebuild = u16(bytes + 22);
    h.mfc_type_server_index = u32(bytes + 44);
    h.flags = u16(bytes + 56);
    h.machine = u16(bytes + 58);
    if (h.version != 19990903u && h.version != 20091201u) {
        result.header = h;
        result.status = DbiStatus::unsupported_version;
        result.error_offset = 4;
        result.error = "Unsupported DBI version";
        return result;
    }

    // Physical order places EC before the optional debug header.
    struct SizeField { std::size_t offset; std::uint32_t DbiHeader::*field; };
    constexpr SizeField fields[] = {
        {24, &DbiHeader::module_info_size},
        {28, &DbiHeader::section_contribution_size},
        {32, &DbiHeader::section_map_size},
        {36, &DbiHeader::file_info_size},
        {40, &DbiHeader::type_server_size},
        {52, &DbiHeader::ec_size},
        {48, &DbiHeader::optional_debug_size}
    };
    std::size_t end = 64;
    std::size_t debug_start = 64;
    for (const auto& f : fields) {
        const auto n = i32(bytes + f.offset);
        if (n < 0) return fail(f.offset, "Negative DBI substream size");
        h.*(f.field) = static_cast<std::uint32_t>(n);
        if (std::size_t(n) > size - end)
            return fail(f.offset, "DBI substream exceeds supplied bytes");
        if (f.offset == 48) debug_start = end;
        end += std::size_t(n);
    }
    if (h.optional_debug_size % 2 != 0)
        return fail(48, "Odd optional debug header size");
    result.header = h;

    std::vector<DbiModule> modules;
    std::size_t pos = 64;
    const std::size_t module_end = pos + h.module_info_size;
    while (pos < module_end) {
        const auto start = pos;
        if (module_end - pos < 64) return fail(pos, "Truncated module record");
        const auto* p = bytes + pos;
        DbiModule m;
        m.contribution.section = u16(p + 4);
        m.contribution.offset = i32(p + 8);
        m.contribution.size = i32(p + 12);
        m.contribution.characteristics = u32(p + 16);
        m.contribution.module_index = u16(p + 20);
        m.contribution.data_crc = u32(p + 24);
        m.contribution.relocation_crc = u32(p + 28);
        m.flags = u16(p + 32);
        m.symbol_stream = stream_index(p + 34);
        m.symbol_bytes = u32(p + 36);
        m.c11_bytes = u32(p + 40);
        m.c13_bytes = u32(p + 44);
        m.source_file_count = u16(p + 48);
        m.source_name_index = u32(p + 56);
        m.pdb_name_index = u32(p + 60);
        pos += 64;
        if (!read_name(bytes, pos, module_end, m.module_name) ||
            !read_name(bytes, pos, module_end, m.object_name))
            return fail(pos, "Unterminated module name");
        const auto padding = (4 - ((pos - start) % 4)) % 4;
        if (padding > module_end - pos) return fail(pos, "Truncated module padding");
        pos += padding;
        modules.push_back(std::move(m));
    }

    std::vector<std::optional<std::uint16_t>> debug_streams;
    for (std::size_t i = 0; i < h.optional_debug_size; i += 2)
        debug_streams.push_back(stream_index(bytes + debug_start + i));
    result.modules = std::move(modules);
    result.debug_streams = std::move(debug_streams);
    result.status = DbiStatus::ok;
    return result;
}

} // namespace cx::debug::pdb
