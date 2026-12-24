// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace cx::debug {

struct ElfError {
    std::uint64_t offset = 0;
    const char* message = nullptr;
};

// All byte spans borrow the input image. Its owner must keep the image alive,
// at the same address and unchanged while the reader or any section is used.
struct ElfSection {
    std::uint64_t file_offset = 0;
    std::uint64_t address = 0;
    std::uint64_t size = 0;
    std::uint64_t flags = 0;
    std::span<const std::byte> bytes;
};

class ElfSections {
public:
    // Reads a complete local artifact supplied by the caller. No file, network,
    // process-memory or symbol-service access occurs. Errors use file offsets.
    // Extended section numbering is unsupported. Section names are bounded to
    // 4096 bytes, including the terminator, and tables to 16384 entries.
    static std::optional<ElfSections> parse(std::span<const std::byte> image,
                                            ElfError& error);

    std::optional<ElfSection> debug_line() const noexcept { return line_; }
    std::optional<ElfSection> debug_info() const noexcept { return info_; }
    std::optional<ElfSection> debug_str() const noexcept { return str_; }
    std::optional<ElfSection> debug_line_str() const noexcept { return line_str_; }
    std::optional<ElfSection> text() const noexcept { return text_; }
    std::optional<ElfSection> debug_ranges() const noexcept { return ranges_; }
    std::optional<ElfSection> debug_rnglists() const noexcept { return rnglists_; }
    std::optional<ElfSection> debug_abbrev() const noexcept {return abbrev_;}
    std::optional<ElfSection> debug_str_offsets() const noexcept {return str_offsets_;}
    std::optional<ElfSection> debug_addr() const noexcept {return addr_;}

private:
    ElfSections() = default;
    std::optional<ElfSection> line_,info_, str_, line_str_, text_, ranges_, rnglists_, abbrev_, str_offsets_, addr_;
};

} // namespace cx::debug
