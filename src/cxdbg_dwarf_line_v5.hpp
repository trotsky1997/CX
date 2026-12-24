// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace cx::debug::line_v5 {

struct HeaderTables {
    std::vector<std::string> directories;
    // Directory indices are zero-based. UINT64_MAX means no directory index.
    std::vector<std::pair<std::string, std::uint64_t>> files;
};

// Decodes the DWARF v5 directory and file tables from the bytes between the
// opcode-length table and the line program. String offsets are little-endian.
// Returns nullopt for malformed, truncated, or unsupported input.
inline std::optional<HeaderTables> decode(
    std::span<const std::uint8_t> field_bytes,
    std::span<const std::uint8_t> line_strings,
    std::span<const std::uint8_t> debug_strings,
    std::size_t offset_size) {
    constexpr std::size_t max_fields = 64;
    constexpr std::size_t max_entries = 1'000'000;
    constexpr std::uint64_t no_directory = std::numeric_limits<std::uint64_t>::max();

    struct Reader {
        std::span<const std::uint8_t> bytes;
        std::size_t pos = 0;
        bool byte(std::uint8_t& out) {
            if (pos >= bytes.size()) return false;
            out = bytes[pos++];
            return true;
        }
        bool fixed(std::size_t n, std::uint64_t& out) {
            if (n > 8 || n > bytes.size() - pos) return false;
            out = 0;
            for (std::size_t i = 0; i < n; ++i) out |= std::uint64_t(bytes[pos++]) << (8 * i);
            return true;
        }
        bool uleb(std::uint64_t& out) {
            out = 0;
            for (unsigned i = 0; i < 10; ++i) {
                std::uint8_t b;
                if (!byte(b)) return false;
                if (i == 9 && (b & 0xfe)) return false;
                out |= std::uint64_t(b & 0x7f) << (i * 7);
                if (!(b & 0x80)) return true;
            }
            return false;
        }
        bool cstring(std::string& out) {
            out.clear();
            while (pos < bytes.size()) {
                const auto c = bytes[pos++];
                if (c == 0) return true;
                out.push_back(static_cast<char>(c));
            }
            return false;
        }
        bool skip(std::size_t n) {
            if (n > bytes.size() - pos) return false;
            pos += n;
            return true;
        }
    } r{field_bytes};

    if (offset_size != 4 && offset_size != 8) return std::nullopt;

    // DW_FORM values used by DWARF v5 line-table descriptors.
    constexpr std::uint64_t form_data2 = 0x05;
    constexpr std::uint64_t form_data4 = 0x06;
    constexpr std::uint64_t form_data8 = 0x07;
    constexpr std::uint64_t form_string = 0x08;
    constexpr std::uint64_t form_data1 = 0x0b;
    constexpr std::uint64_t form_strp = 0x0e;
    constexpr std::uint64_t form_udata = 0x0f;
    constexpr std::uint64_t form_data16 = 0x1e;
    constexpr std::uint64_t form_line_strp = 0x1f;

    struct Descriptor { std::uint64_t content; std::uint64_t form; };
    auto read_descriptors = [&](std::vector<Descriptor>& descriptors) -> bool {
        std::uint64_t count;
        if (!r.uleb(count) || count > max_fields) return false;
        descriptors.reserve(static_cast<std::size_t>(count));
        for (std::uint64_t i = 0; i < count; ++i) {
            Descriptor d{};
            if (!r.uleb(d.content) || !r.uleb(d.form)) return false;
            descriptors.push_back(d);
        }
        return true;
    };
    auto read_string_offset = [&](std::span<const std::uint8_t> section,
                                  std::uint64_t offset, std::string& out) -> bool {
        if (offset >= section.size()) return false;
        out.clear();
        for (std::size_t i = static_cast<std::size_t>(offset); i < section.size(); ++i) {
            if (section[i] == 0) return true;
            out.push_back(static_cast<char>(section[i]));
        }
        return false;
    };
    auto numeric = [&](std::uint64_t form, std::uint64_t& value) -> bool {
        switch (form) {
        case form_data1: return r.fixed(1, value);
        case form_data2: return r.fixed(2, value);
        case form_data4: return r.fixed(4, value);
        case form_data8: return r.fixed(8, value);
        case form_udata: return r.uleb(value);
        default: return false;
        }
    };
    auto path_value = [&](std::uint64_t form, std::string& value) -> bool {
        if (form == form_string) return r.cstring(value);
        std::uint64_t offset;
        if (form == form_line_strp) {
            if (!r.fixed(offset_size, offset)) return false;
            return read_string_offset(line_strings, offset, value);
        }
        if (form == form_strp) {
            if (!r.fixed(offset_size, offset)) return false;
            return read_string_offset(debug_strings, offset, value);
        }
        return false;
    };

    HeaderTables result;
    std::vector<Descriptor> descriptors;
    std::uint64_t count;
    if (!read_descriptors(descriptors) || !r.uleb(count) || count > max_entries)
        return std::nullopt;
    result.directories.reserve(static_cast<std::size_t>(count));
    for (std::uint64_t i = 0; i < count; ++i) {
        std::string path;
        bool have_path = false;
        for (const auto& d : descriptors) {
            if (d.content == 1) {
                if (!path_value(d.form, path)) return std::nullopt;
                have_path = true;
            } else if (d.form == form_data16) {
                if (!r.skip(16)) return std::nullopt;
            } else {
                std::uint64_t ignored;
                if (!numeric(d.form, ignored)) return std::nullopt;
            }
        }
        if (!have_path) return std::nullopt;
        result.directories.push_back(std::move(path));
    }

    descriptors.clear();
    if (!read_descriptors(descriptors) || !r.uleb(count) || count > max_entries)
        return std::nullopt;
    result.files.reserve(static_cast<std::size_t>(count));
    for (std::uint64_t i = 0; i < count; ++i) {
        std::string path;
        bool have_path = false;
        std::uint64_t directory = no_directory;
        for (const auto& d : descriptors) {
            if (d.content == 1) {
                if (!path_value(d.form, path)) return std::nullopt;
                have_path = true;
            } else if (d.content == 2) {
                if (!numeric(d.form, directory)) return std::nullopt;
            } else if (d.form == form_data16) {
                if (!r.skip(16)) return std::nullopt;
            } else {
                std::uint64_t ignored;
                if (!numeric(d.form, ignored)) return std::nullopt;
            }
        }
        if (!have_path) return std::nullopt;
        result.files.emplace_back(std::move(path), directory);
    }
    if (r.pos != field_bytes.size()) return std::nullopt;
    return result;
}

} // namespace cx::debug::line_v5
