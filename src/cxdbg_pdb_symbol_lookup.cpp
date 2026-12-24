// SPDX-License-Identifier: Apache-2.0
#include "cxdbg_pdb_symbol_lookup.hpp"

#include <algorithm>
#include <limits>
#include <numeric>
#include <tuple>
#include <utility>

namespace cx::debug::pdb {
namespace {
LookupBuildResult failure(LookupError error, std::string message) {
    LookupBuildResult result;
    result.error = error;
    result.message = std::move(message);
    return result;
}

bool contains(const Symbol& s, std::uint32_t delta) {
    return delta == 0 || (s.length && delta < *s.length);
}

// A deterministic tie break also preserves distinct records sharing a name/address.
auto symbol_key(const LookupSymbol& s) {
    const auto& v = s.symbol;
    return std::tuple(v.section, v.offset, v.name, static_cast<std::uint16_t>(v.kind),
        v.stream_index, v.module_index, v.record_offset, v.length, v.flags);
}
}

LookupBuildResult build_symbol_lookup(SymbolResult symbols, TpiResult types,
    std::optional<PeAddressSectionTable> sections, const LookupLimits& limits) {
    if (!symbols) {
        auto result = failure(LookupError::symbols, symbols.message);
        result.symbol_error = std::move(symbols);
        return result;
    }
    if (auto* error = std::get_if<TpiError>(&types)) {
        auto result = failure(LookupError::tpi, error->message);
        result.tpi_error = *error;
        return result;
    }
    auto& tpi = std::get<TpiStream>(types);
    if (symbols.symbols.size() > limits.symbols.max_records ||
        symbols.unsupported.size() > limits.symbols.max_records - symbols.symbols.size() ||
        tpi.records.size() > limits.max_types)
        return failure(LookupError::limit_exceeded, "Record limit exceeded");
    for (const auto& s : symbols.symbols) {
        if (s.name.size() > limits.symbols.max_name_bytes)
            return failure(LookupError::limit_exceeded, "Symbol name limit exceeded");
    }
    std::sort(tpi.records.begin(), tpi.records.end(), [](const auto& a, const auto& b) {
        return a.type_index < b.type_index;
    });
    for (std::size_t i = 1; i < tpi.records.size(); ++i) {
        if (tpi.records[i - 1].type_index == tpi.records[i].type_index)
            return failure(LookupError::invalid_types, "Duplicate type index");
    }
    SymbolLookup lookup;
    if (sections) lookup.image_base_ = sections->image_base;
    lookup.unsupported_ = std::move(symbols.unsupported);
    lookup.symbols_.reserve(symbols.symbols.size());
    for (auto& s : symbols.symbols) {
        LookupSymbol entry{std::move(s), {}, {}};
        const auto& v = entry.symbol;
        if (sections && v.section && v.section <= sections->sections.size()) {
            const auto& sec = sections->sections[v.section - 1];
            const auto extent = std::max(sec.virtual_size, sec.raw_size);
            const auto rva = std::uint64_t(sec.virtual_address) + v.offset;
            if (v.offset < extent && rva <= std::numeric_limits<std::uint32_t>::max()) {
                entry.rva = static_cast<std::uint32_t>(rva);
                if (sections->image_base <= std::numeric_limits<std::uint64_t>::max() - rva)
                    entry.preferred_va = sections->image_base + rva;
            }
        }
        lookup.symbols_.push_back(std::move(entry));
    }
    std::sort(lookup.symbols_.begin(), lookup.symbols_.end(), [](const auto& a, const auto& b) {
        return symbol_key(a) < symbol_key(b);
    });
    lookup.types_.reserve(tpi.records.size());
    for (auto& t : tpi.records) {
        const auto layout = std::holds_alternative<UnknownRecord>(t.value)
            ? TypeLayout::unsupported : TypeLayout::supported;
        lookup.types_.push_back({std::move(t), layout});
    }
    lookup.names_.resize(lookup.symbols_.size());
    std::iota(lookup.names_.begin(), lookup.names_.end(), std::size_t{0});
    lookup.addresses_ = lookup.names_;
    std::sort(lookup.names_.begin(), lookup.names_.end(), [&](auto a, auto b) {
        return std::tie(lookup.symbols_[a].symbol.name, a) <
               std::tie(lookup.symbols_[b].symbol.name, b);
    });
    for (auto i : lookup.addresses_) if (lookup.symbols_[i].rva) lookup.rvas_.push_back(i);
    std::sort(lookup.rvas_.begin(), lookup.rvas_.end(), [&](auto a, auto b) {
        return std::tie(lookup.symbols_[a].rva, a) < std::tie(lookup.symbols_[b].rva, b);
    });
    LookupBuildResult result;
    result.lookup = std::move(lookup);
    return result;
}

LookupBuildResult read_symbol_lookup(std::span<const std::byte> file,
    std::optional<std::string_view> pe_image, const LookupLimits& limits) {
    if (file.size() > limits.symbols.max_bytes)
        return failure(LookupError::limit_exceeded, "PDB byte limit exceeded");
    auto symbols = read_pdb_symbols(file, limits.symbols);
    if (!symbols) {
        auto result = failure(LookupError::symbols, symbols.message);
        result.symbol_error = std::move(symbols);
        return result;
    }
    auto stream = extract_msf_stream(file, 2, limits.symbols.msf);
    if (auto* error = std::get_if<MsfError>(&stream)) {
        auto result = failure(LookupError::msf, "Cannot extract TPI stream");
        result.msf_error = *error;
        return result;
    }
    auto types = read_tpi(std::get<std::vector<std::byte>>(stream));
    std::optional<PeAddressSectionTable> sections;
    if (pe_image) {
        auto parsed = parse_pe_address_sections(*pe_image);
        if (!parsed) return failure(LookupError::pe, parsed.message);
        sections = std::move(parsed.table);
    }
    return build_symbol_lookup(std::move(symbols), std::move(types), std::move(sections), limits);
}

std::vector<LookupSymbol> SymbolLookup::exact(std::string_view name) const {
    auto it = std::lower_bound(names_.begin(), names_.end(), name, [&](auto i, auto n) {
        return std::string_view(symbols_[i].symbol.name) < n;
    });
    std::vector<LookupSymbol> result;
    for (; it != names_.end() && symbols_[*it].symbol.name == name; ++it)
        result.push_back(symbols_[*it]);
    return result;
}

std::vector<LookupSymbol> SymbolLookup::prefix(std::string_view name) const {
    auto it = std::lower_bound(names_.begin(), names_.end(), name, [&](auto i, auto n) {
        return std::string_view(symbols_[i].symbol.name) < n;
    });
    std::vector<LookupSymbol> result;
    for (; it != names_.end() && std::string_view(symbols_[*it].symbol.name).starts_with(name); ++it)
        result.push_back(symbols_[*it]);
    return result;
}

std::vector<LookupSymbol> SymbolLookup::at_section(std::uint16_t section, std::uint32_t offset) const {
    if (!section) return {};
    const auto key = std::pair(section, offset);
    auto end = std::upper_bound(addresses_.begin(), addresses_.end(), key, [&](auto k, auto i) {
        const auto& s = symbols_[i].symbol;
        return k < std::pair(s.section, s.offset);
    });
    auto begin = std::lower_bound(addresses_.begin(), end, section, [&](auto i, auto sec) {
        return symbols_[i].symbol.section < sec;
    });
    std::vector<LookupSymbol> result;
    for (auto it = begin; it != end; ++it) {
        const auto& s = symbols_[*it].symbol;
        if (contains(s, offset - s.offset)) result.push_back(symbols_[*it]);
    }
    return result;
}

std::vector<LookupSymbol> SymbolLookup::at_rva(std::uint32_t rva) const {
    auto end = std::upper_bound(rvas_.begin(), rvas_.end(), rva, [&](auto value, auto i) {
        return value < *symbols_[i].rva;
    });
    std::vector<LookupSymbol> result;
    for (auto it = rvas_.begin(); it != end; ++it) {
        const auto& s = symbols_[*it];
        if (contains(s.symbol, rva - *s.rva)) result.push_back(s);
    }
    return result;
}

std::vector<LookupSymbol> SymbolLookup::at_preferred_va(std::uint64_t va) const {
    if (!image_base_ || va < *image_base_ ||
        va - *image_base_ > std::numeric_limits<std::uint32_t>::max()) return {};
    auto result = at_rva(static_cast<std::uint32_t>(va - *image_base_));
    std::erase_if(result, [va](const auto& s) { return s.preferred_va != va &&
        (!s.preferred_va || *s.preferred_va > va ||
         !contains(s.symbol, static_cast<std::uint32_t>(va - *s.preferred_va))); });
    return result;
}

std::optional<LookupType> SymbolLookup::type(std::uint32_t index) const {
    auto it = std::lower_bound(types_.begin(), types_.end(), index, [](const auto& t, auto i) {
        return t.record.type_index < i;
    });
    if (it == types_.end() || it->record.type_index != index) return {};
    return *it;
}

} // namespace cx::debug::pdb
