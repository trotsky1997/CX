// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cxdbg_pdb_public_symbols.hpp"
#include "cxdbg_pdb_type_records.hpp"
#include "cxdbg_pe_section_address.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace cx::debug::pdb {

struct LookupLimits {
    SymbolLimits symbols;
    std::size_t max_types = 1'000'000;
};

enum class LookupError { none, symbols, msf, tpi, pe, limit_exceeded, invalid_types };
enum class TypeLayout { supported, unsupported };

struct LookupSymbol {
    Symbol symbol;
    std::optional<std::uint32_t> rva;
    std::optional<std::uint64_t> preferred_va;
};

struct LookupType {
    TypeRecord record;
    TypeLayout layout = TypeLayout::unsupported;
};

struct LookupBuildResult;

// Owns all records and address information. Query results are independent copies.
class SymbolLookup {
public:
    [[nodiscard]] std::vector<LookupSymbol> exact(std::string_view name) const;
    [[nodiscard]] std::vector<LookupSymbol> prefix(std::string_view name) const;
    // Procedures cover [offset, offset + length); zero-length records match exactly.
    // Public symbols without a length match only their starting address.
    [[nodiscard]] std::vector<LookupSymbol> at_section(
        std::uint16_t section, std::uint32_t offset) const;
    [[nodiscard]] std::vector<LookupSymbol> at_rva(std::uint32_t rva) const;
    [[nodiscard]] std::vector<LookupSymbol> at_preferred_va(std::uint64_t va) const;
    [[nodiscard]] std::optional<LookupType> type(std::uint32_t index) const;
    [[nodiscard]] const std::vector<UnsupportedSymbol>& unsupported_symbols() const noexcept {
        return unsupported_;
    }
    [[nodiscard]] std::size_t symbol_count() const noexcept { return symbols_.size(); }
    [[nodiscard]] std::size_t type_count() const noexcept { return types_.size(); }

private:
    std::vector<LookupSymbol> symbols_;
    std::vector<LookupType> types_;
    std::vector<UnsupportedSymbol> unsupported_;
    std::vector<std::size_t> names_, addresses_, rvas_;
    std::optional<std::uint64_t> image_base_;
    friend LookupBuildResult build_symbol_lookup(SymbolResult, TpiResult,
        std::optional<PeAddressSectionTable>, const LookupLimits&);
};

struct LookupBuildResult {
    LookupError error = LookupError::none;
    std::string message;
    std::optional<SymbolResult> symbol_error;
    std::optional<MsfError> msf_error;
    std::optional<TpiError> tpi_error;
    std::optional<SymbolLookup> lookup;
    explicit operator bool() const noexcept {
        return error == LookupError::none && lookup.has_value();
    }
};

// Consumes parsed records. An optional PE section table enables RVA/VA queries.
[[nodiscard]] LookupBuildResult build_symbol_lookup(SymbolResult symbols, TpiResult types,
    std::optional<PeAddressSectionTable> sections = {}, const LookupLimits& limits = {});

// Reads the supplied MSF PDB and its TPI stream (stream 2). The optional PE
// image is used solely for section address mapping. No filesystem or process access.
[[nodiscard]] LookupBuildResult read_symbol_lookup(std::span<const std::byte> pdb_file,
    std::optional<std::string_view> pe_image = {}, const LookupLimits& limits = {});

} // namespace cx::debug::pdb
