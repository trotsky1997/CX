// SPDX-License-Identifier: Apache-2.0
#include "msvc_library_kind.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <fstream>
#include <limits>
#include <set>
#include <string>
#include <string_view>
#include <utility>

namespace cx::msvc {
namespace {

using Bytes = std::vector<unsigned char>;
constexpr std::size_t max_file_size = 256u * 1024u * 1024u;
constexpr std::size_t max_members = 100000;
constexpr std::size_t max_symbols = 4000000;

bool fits(std::size_t offset, std::size_t count, std::size_t end) {
    return offset <= end && count <= end - offset;
}

std::uint16_t u16(const Bytes& b, std::size_t p) {
    return static_cast<std::uint16_t>(b[p] | (std::uint16_t(b[p + 1]) << 8));
}

std::uint32_t u32(const Bytes& b, std::size_t p) {
    return std::uint32_t(b[p]) | (std::uint32_t(b[p + 1]) << 8) |
           (std::uint32_t(b[p + 2]) << 16) | (std::uint32_t(b[p + 3]) << 24);
}

std::string_view view(const Bytes& b, std::size_t p, std::size_t n) {
    return std::string_view(reinterpret_cast<const char*>(b.data() + p), n);
}

std::string safe_bytes(std::string_view bytes) {
    std::string result;
    constexpr char hex[] = "0123456789abcdef";
    for (unsigned char c : bytes) {
        if (c >= 32 && c < 127 && c != '%') result.push_back(static_cast<char>(c));
        else { result.push_back('%'); result.push_back(hex[c >> 4]); result.push_back(hex[c & 15]); }
    }
    return result;
}

std::string_view trim_spaces(std::string_view s) {
    while (!s.empty() && s.back() == ' ') s.remove_suffix(1);
    return s;
}

bool decimal(std::string_view s, std::size_t& value) {
    if (s.empty()) return false;
    value = 0;
    for (char c : s) {
        if (c < '0' || c > '9') return false;
        const auto digit = static_cast<std::size_t>(c - '0');
        if (value > (std::numeric_limits<std::size_t>::max() - digit) / 10) return false;
        value = value * 10 + digit;
    }
    return true;
}

bool machine_supported(std::uint16_t m) {
    return m == 0x014c || m == 0x8664 || m == 0xaa64 || m == 0x01c4 ||
           m == 0x01c0 || m == 0x0200 || m == 0xa641 || m == 0xa64e;
}

struct MemberKind {
    const char* kind = "unknown";
    const char* reason = "unrecognized-member";
    std::uint16_t machine = 0;
    bool import_symbol = false;
    bool code_or_data = false;
    Json import_object = nullptr;
};

bool starts(std::string_view s, std::string_view prefix) {
    return s.size() >= prefix.size() && s.substr(0, prefix.size()) == prefix;
}

bool import_name(std::string_view s) {
    return starts(s, "__imp_") || starts(s, "_imp__") ||
           starts(s, "__IMPORT_DESCRIPTOR_") || s == "__NULL_IMPORT_DESCRIPTOR" ||
           (!s.empty() && s.front() == '\x7f' && s.find("_NULL_THUNK_DATA") != s.npos);
}

// All offsets in this function are relative to the member payload.
MemberKind inspect(const Bytes& b, std::size_t base, std::size_t size,
                   std::size_t& symbol_budget) {
    MemberKind out;
    auto bad = [&]() { out.kind = "unknown"; out.reason = "malformed-coff"; return out; };
    if (size < 20) return out;
    const std::size_t end = base + size;
    std::size_t header = 20, sections = 0, symptr = 0, symbols = 0, symsize = 18;
    bool big = false;
    if (u16(b, base) == 0 && u16(b, base + 2) == 0xffff) {
        const auto version = u16(b, base + 4);
        out.machine = u16(b, base + 6);
        if (!machine_supported(out.machine)) return out;
        if (version == 0) {
            const std::size_t data_size = u32(b, base + 12);
            const auto flags = u16(b, base + 18);
            const unsigned type = flags & 3u;
            const unsigned name_type = (flags >> 2) & 7u;
            if (type > 2 || name_type > 4 || (flags >> 5) != 0 || data_size != size - 20) return bad();
            std::size_t p = base + 20;
            const unsigned count = name_type == 4 ? 3u : 2u;
            std::array<std::string, 3> names;
            for (unsigned i = 0; i < count; ++i) {
                const auto first = p;
                while (p < end && b[p] != 0) ++p;
                if (p == first || p == end) return bad();
                names[i] = safe_bytes(view(b, first, p - first));
                ++p;
            }
            if (p != end) return bad();
            constexpr const char* types[] = {"code", "data", "const"};
            constexpr const char* name_types[] = {"ordinal", "name", "name-no-prefix", "name-undecorate", "export-as"};
            out.import_object = {{"symbol", names[0]}, {"dll", names[1]},
                {"importType", types[type]}, {"nameType", name_types[name_type]},
                {"byteEncoding", "percent-escaped"}};
            out.import_object[name_type == 0 ? "ordinal" : "hint"] = u16(b, base + 16);
            if (name_type == 4) out.import_object["exportAs"] = names[2];
            out.kind = "import";
            out.reason = "short-import-header";
            out.import_symbol = true;
            return out;
        }
        constexpr std::array<unsigned char, 16> big_id{
            0xc7, 0xa1, 0xba, 0xd1, 0xee, 0xba, 0xa9, 0x4b,
            0xaf, 0x20, 0xfa, 0xf6, 0x6a, 0xa4, 0xdc, 0xb8};
        if (version < 2 || size < 56 ||
            !std::equal(big_id.begin(), big_id.end(), b.begin() + base + 12)) return out;
        big = true;
        header = 56;
        sections = u32(b, base + 44);
        symptr = u32(b, base + 48);
        symbols = u32(b, base + 52);
        symsize = 20;
    } else {
        out.machine = u16(b, base);
        if (!machine_supported(out.machine)) return out;
        sections = u16(b, base + 2);
        if (u16(b, base + 16) != 0) return bad(); // Object files have no optional header.
        symptr = u32(b, base + 8);
        symbols = u32(b, base + 12);
    }
    if (sections == 0 || sections > (size - header) / 40) return bad();
    const std::size_t section_end = header + sections * 40;
    std::size_t idata_sections = 0;
    for (std::size_t i = 0; i < sections; ++i) {
        const std::size_t p = base + header + i * 40;
        auto name = view(b, p, 8);
        const auto zero = name.find('\0');
        if (zero != name.npos) name = name.substr(0, zero);
        const auto raw_size = u32(b, p + 16);
        const auto raw_ptr = u32(b, p + 20);
        const auto flags = u32(b, p + 36);
        if (raw_ptr != 0 && (raw_ptr < section_end || !fits(raw_ptr, raw_size, size))) return bad();
        if (raw_size && raw_ptr == 0 && !(flags & 0x80u)) return bad();
        const auto reloc = u32(b, p + 24);
        const auto reloc_count = u16(b, p + 32);
        if (reloc_count && (reloc < section_end || !fits(reloc, std::size_t(reloc_count) * 10, size))) return bad();
        const auto lines = u32(b, p + 28);
        const auto line_count = u16(b, p + 34);
        if (line_count && (lines < section_end || !fits(lines, std::size_t(line_count) * 6, size))) return bad();
        if (name == ".idata" || starts(name, ".idata$")) ++idata_sections;
        else if ((flags & 0xe0u) && !starts(name, ".debug") && !starts(name, ".drectve") &&
                 !starts(name, ".llvm") && !starts(name, ".pdata") && !starts(name, ".xdata")) out.code_or_data = true;
    }
    if (symbols || symptr) {
        if (symptr < section_end || symptr > size || symbols > (size - symptr) / symsize) return bad();
        if (symbols > symbol_budget) { out.reason = "symbol-limit"; return out; }
        symbol_budget -= symbols;
        const std::size_t strptr = symptr + symbols * symsize;
        if (!fits(strptr, 4, size)) return bad();
        const std::size_t strsize = u32(b, base + strptr);
        if (strsize < 4 || !fits(strptr, strsize, size)) return bad();
        for (std::size_t i = 0; i < symbols;) {
            const std::size_t p = base + symptr + i * symsize;
            std::string_view name;
            if (u32(b, p) == 0) {
                const std::size_t off = u32(b, p + 4);
                if (off < 4 || off >= strsize) return bad();
                const auto begin = base + strptr + off;
                std::size_t stop = begin;
                while (stop < base + strptr + strsize && b[stop] != 0) ++stop;
                if (stop == base + strptr + strsize) return bad();
                name = view(b, begin, stop - begin);
            } else {
                name = view(b, p, 8);
                const auto z = name.find('\0');
                if (z != name.npos) name = name.substr(0, z);
            }
            const auto section = big ? u32(b, p + 12) : std::uint32_t(u16(b, p + 12));
            const auto storage = b[p + symsize - 2];
            const auto aux = b[p + symsize - 1];
            // Undefined __imp_ references in ordinary objects do not make them imports.
            if (storage == 2 && section > 0 && section <= sections && import_name(name)) out.import_symbol = true;
            if (aux > symbols - i - 1) return bad();
            i += std::size_t(aux) + 1;
        }
    }
    if (out.import_symbol && idata_sections) {
        out.kind = "import";
        out.reason = "defined-import-symbol-and-idata";
    } else if (idata_sections && !out.code_or_data) {
        // An isolated .idata section is insufficient to establish an import library.
        out.reason = "unconfirmed-idata";
    } else {
        out.kind = "static";
        out.reason = big ? "coff-bigobj" : "coff-object";
    }
    return out;
}

Json initial() {
    return Json{{"format", "cx-msvc-library-kind/1"}, {"libraryKind", "unknown"},
                {"archive", false}, {"complete", false}, {"members", Json::array()},
                {"shortImportCount", 0}, {"importDlls", Json::array()},
                {"counts", {{"import", 0}, {"static", 0}, {"unknown", 0}, {"special", 0}}},
                {"issues", Json::array()}};
}

void issue(Json& result, const char* code, std::size_t offset) {
    result["issues"].push_back({{"code", code}, {"offset", offset}});
}

} // namespace

Json classify_library(const std::vector<unsigned char>& bytes) {
    Json result = initial();
    result["size"] = bytes.size();
    if (bytes.size() > max_file_size) { issue(result, "file-limit", 0); return result; }
    if (bytes.size() < 8 || view(bytes, 0, 8) != "!<arch>\n") {
        issue(result, "not-coff-archive", 0);
        return result;
    }
    result["archive"] = true;
    std::size_t pos = 8, member_count = 0, symbol_budget = max_symbols;
    std::size_t imports = 0, statics = 0, unknown = 0, special = 0, short_imports = 0;
    std::set<std::string> import_dlls;
    std::size_t long_start = 0, long_size = 0;
    bool complete = true;
    while (pos < bytes.size()) {
        if (++member_count > max_members) { issue(result, "member-limit", pos); complete = false; break; }
        if (!fits(pos, 60, bytes.size())) { issue(result, "truncated-header", pos); complete = false; break; }
        if (bytes[pos + 58] != '`' || bytes[pos + 59] != '\n') {
            issue(result, "invalid-member-header", pos); complete = false; break;
        }
        std::size_t length = 0;
        if (!decimal(trim_spaces(view(bytes, pos + 48, 10)), length) || !fits(pos + 60, length, bytes.size())) {
            issue(result, "invalid-member-size", pos); complete = false; break;
        }
        const std::size_t data = pos + 60;
        const std::size_t next = data + length;
        auto raw_name = trim_spaces(view(bytes, pos, 16));
        std::string name(raw_name);
        std::size_t payload = data, payload_size = length;
        bool is_special = raw_name == "/" || raw_name == "//" || raw_name == "/SYM64/";
        bool name_ok = true;
        if (raw_name == "//") { long_start = data; long_size = length; }
        else if (starts(raw_name, "#1/")) {
            std::size_t n = 0;
            if (!decimal(raw_name.substr(3), n) || n > length) name_ok = false;
            else {
                auto s = view(bytes, data, n);
                while (!s.empty() && s.back() == '\0') s.remove_suffix(1);
                name.assign(s);
                payload += n;
                payload_size -= n;
            }
        } else if (!is_special && !raw_name.empty() && raw_name.front() == '/') {
            std::size_t off = 0;
            if (!decimal(raw_name.substr(1), off) || off >= long_size ||
                (off && bytes[long_start + off - 1] != '\n' && bytes[long_start + off - 1] != 0)) name_ok = false;
            else {
                std::size_t stop = off;
                while (stop < long_size && bytes[long_start + stop] != '\n' && bytes[long_start + stop] != 0) ++stop;
                if (stop == long_size) name_ok = false;
                else {
                    auto s = view(bytes, long_start + off, stop - off);
                    if (!s.empty() && s.back() == '/') s.remove_suffix(1);
                    name.assign(s);
                }
            }
        } else if (!is_special && !name.empty() && name.back() == '/') name.pop_back();
        Json member = {{"offset", pos}, {"size", length}, {"payloadOffset", payload}, {"payloadSize", payload_size}};
        // Archive names need not be UTF-8. Escape non-ASCII bytes for valid JSON.
        member["name"] = safe_bytes(name);
        if (is_special) {
            ++special;
            member["kind"] = "special";
            member["reason"] = raw_name == "//" ? "long-name-table" : "archive-symbol-table";
        } else if (!name_ok || name.empty()) {
            ++unknown; complete = false;
            member["kind"] = "unknown";
            member["reason"] = "invalid-member-name";
            issue(result, "invalid-member-name", pos);
        } else {
            const auto k = inspect(bytes, payload, payload_size, symbol_budget);
            member["kind"] = k.kind;
            member["reason"] = k.reason;
            member["machine"] = k.machine;
            member["definedImportSymbol"] = k.import_symbol;
            if (!k.import_object.is_null()) {
                member["importObject"] = k.import_object;
                ++short_imports;
                const auto dll = k.import_object.at("dll").get<std::string>();
                if (import_dlls.insert(dll).second) result["importDlls"].push_back(dll);
            }
            if (std::string_view(k.kind) == "import") ++imports;
            else if (std::string_view(k.kind) == "static") ++statics;
            else {
                ++unknown;
                complete = false;
                if (std::string_view(k.reason) == "malformed-coff" || std::string_view(k.reason) == "symbol-limit")
                    issue(result, k.reason, pos);
            }
        }
        result["members"].push_back(std::move(member));
        pos = next;
        if (length & 1u) {
            if (pos >= bytes.size() || bytes[pos] != '\n') {
                issue(result, "invalid-member-padding", pos); complete = false; break;
            }
            ++pos;
        }
    }
    result["counts"] = {{"import", imports}, {"static", statics}, {"unknown", unknown}, {"special", special}};
    result["shortImportCount"] = short_imports;
    result["complete"] = complete;
    // A mixed result remains conclusive even with unrecognized members.
    if (imports && statics) result["libraryKind"] = "mixed";
    else if (complete && imports) result["libraryKind"] = "import";
    else if (complete && statics) result["libraryKind"] = "static";
    return result;
}

Json classify_library_file(const Path& file) {
    Json result = initial();
    std::ifstream input(file, std::ios::binary | std::ios::ate);
    if (!input) { issue(result, "open-failed", 0); return result; }
    const auto end = input.tellg();
    if (end < std::streampos(0)) { issue(result, "size-failed", 0); return result; }
    const auto length = static_cast<std::uintmax_t>(static_cast<std::streamoff>(end));
    if (length > max_file_size) { issue(result, "file-limit", 0); return result; }
    Bytes bytes(static_cast<std::size_t>(length));
    input.seekg(0, std::ios::beg);
    if (!input || (!bytes.empty() && !input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())))) {
        issue(result, "read-failed", 0);
        return result;
    }
    return classify_library(bytes);
}

} // namespace cx::msvc
