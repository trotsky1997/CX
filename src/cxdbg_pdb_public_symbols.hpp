// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cxdbg_pdb_msf.hpp"
#include "cxdbg_pdb_dbi.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace cx::debug::pdb {

enum class SymbolKind : std::uint16_t {
    local_proc32 = 0x110f,
    global_proc32 = 0x1110,
    public32 = 0x110e
};

enum class SymbolError {
    none, truncated, invalid_record, unterminated_name, limit_exceeded,
    unsupported_signature, missing_symbol_stream, msf_error, dbi_error,
    unsupported_dbi_version, invalid_module_size
};

struct SymbolLimits {
    std::size_t max_bytes = 256u * 1024u * 1024u;
    std::size_t max_records = 1'000'000;
    std::size_t max_name_bytes = 1024u * 1024u;
    MsfLimits msf;
};

struct Symbol {
    SymbolKind kind = SymbolKind::public32;
    std::string name;
    std::uint16_t section = 0;
    std::uint32_t offset = 0;
    std::optional<std::uint32_t> length;
    std::uint32_t flags = 0;
    std::size_t record_offset = 0;
    std::optional<std::uint16_t> stream_index;
    std::optional<std::size_t> module_index;
};

struct UnsupportedSymbol {
    std::uint16_t kind = 0;
    std::size_t record_offset = 0;
    std::optional<std::uint16_t> stream_index;
    std::optional<std::size_t> module_index;
};

struct SymbolResult {
    SymbolError error = SymbolError::none;
    std::size_t error_offset = 0;
    std::string message;
    std::optional<MsfError> msf_error;
    std::optional<std::uint16_t> stream_index;
    std::optional<std::size_t> module_index;
    std::vector<Symbol> symbols;
    std::vector<UnsupportedSymbol> unsupported;
    explicit operator bool() const noexcept { return error == SymbolError::none; }
};

// Parse a sequence of CodeView symbol records, starting at a record length.
// Each length includes the kind and any padding inside that record.
// Unknown kinds are retained in unsupported. Names are copied as bytes.
// Failure returns no partial symbols or unsupported records.
[[nodiscard]] SymbolResult parse_symbol_records(
    std::span<const std::byte> bytes, const SymbolLimits& limits = {});

// Read the DBI symbol-record stream and each present module symbol region.
// Module regions include the four-byte C13 signature. Offsets in results
// are relative to their respective streams, including that signature.
// Only caller-supplied MSF bytes are accessed. No paths are opened.
[[nodiscard]] SymbolResult read_pdb_symbols(
    std::span<const std::byte> file, const SymbolLimits& limits = {});

} // namespace cx::debug::pdb
