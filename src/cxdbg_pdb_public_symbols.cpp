// SPDX-License-Identifier: Apache-2.0
#include "cxdbg_pdb_public_symbols.hpp"

#include <algorithm>
#include <utility>
#include <variant>

namespace cx::debug::pdb {
namespace {

std::uint16_t u16(std::span<const std::byte> b, std::size_t p) {
    return static_cast<std::uint16_t>(std::to_integer<unsigned>(b[p]) |
        (std::to_integer<unsigned>(b[p + 1]) << 8));
}

std::uint32_t u32(std::span<const std::byte> b, std::size_t p) {
    return static_cast<std::uint32_t>(u16(b, p)) |
        (static_cast<std::uint32_t>(u16(b, p + 2)) << 16);
}

SymbolResult failure(SymbolError error, std::size_t offset, const char* message) {
    SymbolResult r;
    r.error = error;
    r.error_offset = offset;
    r.message = message;
    return r;
}

SymbolResult parse_records(std::span<const std::byte> b, const SymbolLimits& limits,
                           std::size_t base, std::size_t& records) {
    if (b.size() > limits.max_bytes)
        return failure(SymbolError::limit_exceeded, base, "Symbol byte limit exceeded");
    SymbolResult result;
    std::size_t pos = 0;
    while (pos < b.size()) {
        if (records >= limits.max_records)
            return failure(SymbolError::limit_exceeded, base + pos, "Symbol record limit exceeded");
        ++records;
        if (b.size() - pos < 2)
            return failure(SymbolError::truncated, base + pos, "Truncated record length");
        const std::size_t length = u16(b, pos);
        if (length < 2)
            return failure(SymbolError::invalid_record, base + pos, "Record length excludes kind");
        if (length > b.size() - pos - 2)
            return failure(SymbolError::truncated, base + pos, "Record exceeds symbol region");
        const auto kind = u16(b, pos + 2);
        const auto payload = b.subspan(pos + 4, length - 2);
        const bool pub = kind == static_cast<std::uint16_t>(SymbolKind::public32);
        const bool proc = kind == static_cast<std::uint16_t>(SymbolKind::global_proc32) ||
                          kind == static_cast<std::uint16_t>(SymbolKind::local_proc32);
        if (!pub && !proc) {
            result.unsupported.push_back({kind, base + pos, {}, {}});
        } else {
            const std::size_t fixed = pub ? 10 : 35;
            if (payload.size() < fixed)
                return failure(SymbolError::invalid_record, base + pos, "Short symbol payload");
            Symbol s;
            s.kind = static_cast<SymbolKind>(kind);
            s.record_offset = base + pos;
            if (pub) {
                s.flags = u32(payload, 0);
                s.offset = u32(payload, 4);
                s.section = u16(payload, 8);
            } else {
                s.length = u32(payload, 12);
                s.offset = u32(payload, 28);
                s.section = u16(payload, 32);
                s.flags = std::to_integer<std::uint8_t>(payload[34]);
            }
            std::size_t end = fixed;
            while (end < payload.size() && payload[end] != std::byte{0}) {
                if (end - fixed >= limits.max_name_bytes)
                    return failure(SymbolError::limit_exceeded, base + pos, "Symbol name limit exceeded");
                ++end;
            }
            if (end == payload.size())
                return failure(SymbolError::unterminated_name, base + pos, "Unterminated symbol name");
            s.name.reserve(end - fixed);
            for (std::size_t i = fixed; i < end; ++i)
                s.name.push_back(static_cast<char>(std::to_integer<unsigned char>(payload[i])));
            result.symbols.push_back(std::move(s));
        }
        pos += length + 2;
    }
    return result;
}

SymbolResult stream_failure(const MsfError& e, std::uint16_t index,
                            std::optional<std::size_t> module = {}) {
    auto r = failure(SymbolError::msf_error, 0, "Cannot extract MSF stream");
    r.msf_error = e;
    r.stream_index = index;
    r.module_index = module;
    return r;
}

void append_records(SymbolResult& dst, SymbolResult&& src, std::uint16_t stream,
                    std::optional<std::size_t> module) {
    for (auto& s : src.symbols) {
        s.stream_index = stream;
        s.module_index = module;
        dst.symbols.push_back(std::move(s));
    }
    for (auto& s : src.unsupported) {
        s.stream_index = stream;
        s.module_index = module;
        dst.unsupported.push_back(std::move(s));
    }
}

} // namespace

SymbolResult parse_symbol_records(std::span<const std::byte> bytes, const SymbolLimits& limits) {
    std::size_t records = 0;
    return parse_records(bytes, limits, 0, records);
}

SymbolResult read_pdb_symbols(std::span<const std::byte> file, const SymbolLimits& limits) {
    auto dbi_stream = extract_msf_stream(file, 3, limits.msf);
    if (const auto* e = std::get_if<MsfError>(&dbi_stream))
        return stream_failure(*e, 3);
    const auto& db = std::get<std::vector<std::byte>>(dbi_stream);
    const auto dbi = read_dbi(reinterpret_cast<const std::uint8_t*>(db.data()), db.size());
    if (dbi.status != DbiStatus::ok || !dbi.header) {
        auto r = failure(dbi.status == DbiStatus::unsupported_version ?
                         SymbolError::unsupported_dbi_version : SymbolError::dbi_error,
                         dbi.error_offset, "Invalid or unsupported DBI stream");
        r.stream_index = 3;
        if (!dbi.error.empty()) r.message = dbi.error;
        return r;
    }
    SymbolResult result;
    std::size_t records = 0;
    std::size_t total_bytes = 0;
    auto consume = [&](std::uint16_t index, std::optional<std::size_t> module,
                       std::uint32_t module_bytes) -> SymbolResult {
        auto extracted = extract_msf_stream(file, index, limits.msf);
        if (const auto* e = std::get_if<MsfError>(&extracted))
            return stream_failure(*e, index, module);
        const auto& data = std::get<std::vector<std::byte>>(extracted);
        std::span<const std::byte> region(data);
        std::size_t base = 0;
        if (module) {
            if (module_bytes < 4 || module_bytes > region.size())
                return failure(SymbolError::invalid_module_size, 0, "Invalid module symbol size");
            region = region.first(module_bytes);
            if (u32(region, 0) != 4)
                return failure(SymbolError::unsupported_signature, 0, "Unsupported module symbol signature");
            base = 4;
            region = region.subspan(base);
        }
        if (region.size() > limits.max_bytes - total_bytes)
            return failure(SymbolError::limit_exceeded, base, "Total symbol byte limit exceeded");
        total_bytes += region.size();
        return parse_records(region, limits, base, records);
    };
    if (dbi.header->symbol_record_stream) {
        const auto index = *dbi.header->symbol_record_stream;
        auto r = consume(index, {}, 0);
        if (!r) {
            r.stream_index = index;
            return r;
        }
        append_records(result, std::move(r), index, {});
    }
    for (std::size_t i = 0; i < dbi.modules.size(); ++i) {
        const auto& m = dbi.modules[i];
        if (!m.symbol_stream) {
            if (m.symbol_bytes != 0) {
                auto r = failure(SymbolError::missing_symbol_stream, 0, "Module declares symbols without a stream");
                r.module_index = i;
                return r;
            }
            continue;
        }
        if (m.symbol_bytes == 0) continue;
        auto r = consume(*m.symbol_stream, i, m.symbol_bytes);
        if (!r) {
            r.stream_index = *m.symbol_stream;
            r.module_index = i;
            return r;
        }
        append_records(result, std::move(r), *m.symbol_stream, i);
    }
    return result;
}

} // namespace cx::debug::pdb
