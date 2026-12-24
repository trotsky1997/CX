// SPDX-License-Identifier: Apache-2.0
#include "cxdbg_dwarf_die_index.hpp"

#include <limits>
#include <span>
#include <unordered_map>

namespace cx::debug {
namespace {
enum class Read { ok, truncated, malformed };

Read uleb(std::span<const std::uint8_t> b, std::size_t& p, std::uint64_t& v) {
    v = 0;
    for (unsigned i = 0; i < 10; ++i) {
        if (p >= b.size()) return Read::truncated;
        const auto c = b[p++];
        const auto payload = static_cast<std::uint8_t>(c & 0x7f);
        if (i == 9 && payload > 1) return Read::malformed;
        v |= static_cast<std::uint64_t>(payload) << (i * 7);
        if (!(c & 0x80)) return Read::ok;
    }
    return Read::malformed;
}
Read sleb(const std::vector<std::uint8_t>& b, std::size_t& p, std::int64_t& v) {
    std::uint64_t bits = 0;
    unsigned shift = 0;
    for (unsigned i = 0; i < 10; ++i) {
        if (p >= b.size()) return Read::truncated;
        const auto c = b[p++];
        const auto payload = static_cast<std::uint8_t>(c & 0x7f);
        if (shift == 63) {
            if (payload != 0 && payload != 0x7f) return Read::malformed;
            if (payload == 0x7f) bits |= std::uint64_t{1} << 63;
        } else bits |= static_cast<std::uint64_t>(payload) << shift;
        shift += 7;
        if (!(c & 0x80)) {
            if (shift < 64 && (c & 0x40)) bits |= (~std::uint64_t{0}) << shift;
            v = static_cast<std::int64_t>(bits);
            return Read::ok;
        }
    }
    return Read::malformed;
}

DwarfDieIndexResult fail(DwarfDieErrorCode c, const char* m) {
    DwarfDieIndexResult r; r.error = c; r.message = m; return r;
}

bool fixed(const std::vector<std::uint8_t>& b, std::size_t& p, std::size_t end,
           unsigned n, bool little, std::uint64_t& out) {
    if (n > 8 || p > end || n > end - p) return false;
    out = 0;
    for (unsigned i = 0; i < n; ++i) {
        const unsigned shift = little ? i * 8 : (n - i - 1) * 8;
        out |= static_cast<std::uint64_t>(b[p++]) << shift;
    }
    return true;
}

bool string_at(const std::vector<std::uint8_t>& b, std::size_t& p, std::size_t end,
               std::size_t limit, std::string& out) {
    const auto start = p;
    while (p < end && b[p] != 0) {
        if (p - start >= limit) return false;
        ++p;
    }
    if (p == end) return false;
    out.assign(reinterpret_cast<const char*>(b.data() + start), p - start);
    ++p;
    return true;
}

bool take_length(const std::vector<std::uint8_t>& b, std::size_t& p,
                 std::size_t end, std::uint8_t os, std::uint64_t& n) {
    if (os == 1) { if (p >= end) return false; n = b[p++]; return true; }
    return fixed(b, p, end, os, true, n);
}
} // namespace

DwarfDieIndexResult parse_dwarf_die_index(
    const std::vector<std::uint8_t>& info, const std::vector<std::uint8_t>& abbrev_bytes,
    const std::vector<std::uint8_t>& str, std::size_t max_units, std::size_t max_dies,
    std::size_t max_attributes, std::size_t max_string_bytes,
    std::size_t max_expression_bytes, std::size_t max_total_expression_bytes,
    const std::vector<std::uint8_t>& line_str) {
    auto abbrev = parse_dwarf_abbrev(abbrev_bytes);
    if (!abbrev) return fail(DwarfDieErrorCode::missing_abbrev_table, "invalid .debug_abbrev section");
    std::unordered_map<std::uint64_t, const DwarfAbbrevTable*> tables;
    for (const auto& t : abbrev.tables) tables.emplace(t.offset, &t);
    DwarfDieIndexResult result;
    std::size_t p = 0, attr_total = 0, expression_total = 0;
    while (p < info.size()) {
        if (result.units.size() >= max_units) return fail(DwarfDieErrorCode::resource_limit, "unit limit exceeded");
        const std::size_t unit_start = p;
        std::uint64_t length = 0;
        if (!fixed(info, p, info.size(), 4, true, length)) return fail(DwarfDieErrorCode::truncated_input, "truncated unit length");
        std::uint8_t os = 4;
        if (length == 0xffffffffu) {
            if (!fixed(info, p, info.size(), 8, true, length)) return fail(DwarfDieErrorCode::truncated_input, "truncated DWARF64 length");
            os = 8;
        } else if (length >= 0xfffffff0u) return fail(DwarfDieErrorCode::invalid_unit_length, "reserved initial unit length");
        if (length > info.size() - p) return fail(DwarfDieErrorCode::invalid_unit_length, "unit extends beyond .debug_info");
        const std::size_t end = p + static_cast<std::size_t>(length);
        DwarfDieUnit unit; unit.offset = unit_start; unit.end_offset = end; unit.offset_size = os;
        std::uint64_t version = 0, abbrev_offset = 0, x = 0;
        if (!fixed(info, p, end, 2, true, version)) return fail(DwarfDieErrorCode::truncated_input, "truncated unit version");
        if (version < 2 || version > 5) return fail(DwarfDieErrorCode::unsupported_version, "unsupported DWARF version");
        unit.version = static_cast<std::uint8_t>(version);
        std::uint64_t type = 0;
        if (version == 5) {
            if (p >= end) return fail(DwarfDieErrorCode::truncated_input, "truncated DWARF5 unit header");
            type = info[p++]; unit.unit_type = type;
            if (p >= end) return fail(DwarfDieErrorCode::truncated_input, "truncated address size");
            unit.address_size = info[p++];
            if (!fixed(info, p, end, os, true, abbrev_offset)) return fail(DwarfDieErrorCode::truncated_input, "truncated abbreviation offset");
            if (type == 2 || type == 6) {
                if (!fixed(info, p, end, os, true, x) || !fixed(info, p, end, os, os, x)) return fail(DwarfDieErrorCode::truncated_input, "truncated type unit header");
            } else if (type == 4 || type == 5) {
                if (!fixed(info, p, end, os, os, x)) return fail(DwarfDieErrorCode::truncated_input, "truncated skeleton unit header");
            } else if (type != 1 && type != 3) return fail(DwarfDieErrorCode::malformed_header, "invalid DWARF5 unit type");
        } else {
            if (!fixed(info, p, end, os, true, abbrev_offset)) return fail(DwarfDieErrorCode::truncated_input, "truncated abbreviation offset");
            if (p >= end) return fail(DwarfDieErrorCode::truncated_input, "truncated address size");
            unit.address_size = info[p++];
        }
        if (unit.address_size != 1 && unit.address_size != 2 && unit.address_size != 4 && unit.address_size != 8)
            return fail(DwarfDieErrorCode::malformed_header, "invalid address size");
        unit.abbrev_offset=abbrev_offset;
        const auto ti = tables.find(abbrev_offset);
        if (ti == tables.end()) return fail(DwarfDieErrorCode::missing_abbrev_table, "unit abbreviation offset has no table");
        std::unordered_map<std::uint64_t, const DwarfAbbrevEntry*> entries;
        for (const auto& a : ti->second->entries) entries.emplace(a.code, &a);
        unit.first_die = p;
        std::vector<std::size_t> parents;
        while (p < end) {
            const auto die_offset=p;
            std::uint64_t code = 0;
            auto rs = uleb(info, p, code);
            if (rs == Read::truncated) return fail(DwarfDieErrorCode::truncated_input, "truncated DIE abbreviation code");
            if (rs == Read::malformed) return fail(DwarfDieErrorCode::malformed_uleb128, "malformed DIE abbreviation code");
            if (code == 0) {
                if (parents.empty()) return fail(DwarfDieErrorCode::malformed_header, "unexpected null DIE");
                parents.pop_back(); continue;
            }
            if (result.dies.size() >= max_dies) return fail(DwarfDieErrorCode::resource_limit, "DIE limit exceeded");
            const auto ai = entries.find(code);
            if (ai == entries.end()) return fail(DwarfDieErrorCode::invalid_abbrev_code, "DIE uses unknown abbreviation code");
            DwarfDie die; die.offset = die_offset; die.abbreviation_code = code; die.tag = ai->second->tag;
            die.unit_index = result.units.size();
            if (!parents.empty()) die.parent_index = parents.back();
            const std::size_t di = result.dies.size();
            if (die.parent_index != static_cast<std::size_t>(-1)) result.dies[die.parent_index].children.push_back(di);
            for (const auto& spec : ai->second->attributes) {
                if (attr_total >= max_attributes) return fail(DwarfDieErrorCode::resource_limit, "attribute limit exceeded");
                ++attr_total;
                DwarfDieAttribute a; a.name = spec.name; a.form = spec.form;
                std::uint64_t value = 0; std::int64_t sv = 0;
                auto form = spec.form;
                if (form == 0x16) { rs = uleb(info, p, form); if (rs != Read::ok) return fail(rs == Read::truncated ? DwarfDieErrorCode::truncated_input : DwarfDieErrorCode::malformed_uleb128, "invalid indirect form"); }
                a.form = form;
                switch (form) {
                case 0x01: if (!fixed(info,p,end,unit.address_size,true,value)) return fail(DwarfDieErrorCode::truncated_input,"truncated address"); a.unsigned_value=value; a.has_unsigned_value=true; break;
                case 0x03: case 0x04: case 0x09: case 0x0a: case 0x18: {
                    std::uint64_t length = 0;
                    if (form == 0x09 || form == 0x18) {
                        const auto length_status = uleb(std::span(info).first(end), p, length);
                        if (length_status == Read::malformed)
                            return fail(DwarfDieErrorCode::malformed_uleb128, "invalid block length");
                        if (length_status == Read::truncated)
                            return fail(DwarfDieErrorCode::truncated_input, "truncated block length");
                    } else {
                        const unsigned width = form == 0x03 ? 2 : form == 0x04 ? 4 : 1;
                        if (!fixed(info, p, end, width, true, length))
                            return fail(DwarfDieErrorCode::truncated_input, "truncated block length");
                    }
                    if (p > end || length > end - p)
                        return fail(DwarfDieErrorCode::truncated_input, "truncated block data");
                    const auto size = static_cast<std::size_t>(length);
                    if (form == 0x18 || a.name == 0x02 || a.name == 0x40) {
                        if (size > max_expression_bytes || size > max_total_expression_bytes - expression_total)
                            return fail(DwarfDieErrorCode::resource_limit, "DWARF expression payload exceeds its limit");
                        a.expression_bytes.assign(info.data() + p, info.data() + p + size);
                        a.has_expression_value = true;
                        expression_total += size;
                    }
                    p += size;
                    break;
                }
                case 0x17:
                    if (!fixed(info, p, end, os, true, value))
                        return fail(DwarfDieErrorCode::truncated_input, "truncated section offset");
                    a.unsigned_value = value;
                    a.has_unsigned_value = true;
                    break;
                case 0x05: case 0x06: case 0x07: case 0x0b: case 0x0c: {
                    unsigned n = form==0x05?2:form==0x06?4:form==0x07?8:1;
                    if (!fixed(info,p,end,n,true,value)) return fail(DwarfDieErrorCode::truncated_input,"truncated constant");
                    a.unsigned_value=value; a.has_unsigned_value=true; break;
                }
                case 0x0d: rs=sleb(info,p,sv); if(rs!=Read::ok) return fail(DwarfDieErrorCode::malformed_sleb128,"invalid signed constant"); a.signed_value=sv; a.has_signed_value=true; break;
                case 0x0f: rs=uleb(info,p,value); if(rs!=Read::ok) return fail(DwarfDieErrorCode::malformed_uleb128,"invalid unsigned constant"); a.unsigned_value=value; a.has_unsigned_value=true; break;
                case 0x08: if(!string_at(info,p,end,max_string_bytes,a.string_value)) return fail(DwarfDieErrorCode::unterminated_string,"invalid inline string"); a.has_string_value=true; break;
                case 0x0e: case 0x1f: {
                    if(!fixed(info,p,end,os,true,value)) return fail(DwarfDieErrorCode::truncated_input,"truncated string offset");
                    if(form==0x1f && line_str.empty()) return fail(DwarfDieErrorCode::unsupported_form,"DW_FORM_line_strp requires .debug_line_str");
                    const auto& strings = form == 0x1f ? line_str : str;
                    if(value>=strings.size()) return fail(DwarfDieErrorCode::truncated_input, form == 0x1f ? "string offset outside .debug_line_str" : "string offset outside .debug_str");
                    auto index=static_cast<std::size_t>(value);
                    if(!string_at(strings,index,strings.size(),max_string_bytes,a.string_value))
                        return fail(DwarfDieErrorCode::unterminated_string, form == 0x1f ? "invalid .debug_line_str string" : "invalid .debug_str string");
                    a.has_string_value=true; break;
                }
                case 0x10: case 0x11: case 0x12: case 0x13: case 0x14: case 0x15: case 0x20: {
                    unsigned n = form==0x11 ? 1 : form==0x12 ? 2 : form==0x13 ? 4 : form==0x14 ? 8 : form==0x20 ? os : 0;
                    if(n) { if(!fixed(info,p,end,n,true,value)) return fail(DwarfDieErrorCode::truncated_input,"truncated reference"); }
                    else { rs=uleb(info,p,value); if(rs!=Read::ok) return fail(DwarfDieErrorCode::malformed_uleb128,"invalid reference"); }
                    if(form==0x10 && value>=end) return fail(DwarfDieErrorCode::invalid_reference,"unit-relative reference outside unit");
                    a.unsigned_value=value; a.has_unsigned_value=true; break;
                }
                case 0x19: a.unsigned_value=1; a.has_unsigned_value=true; break;
                case 0x21: if(!spec.has_implicit_const) return fail(DwarfDieErrorCode::malformed_header,"missing implicit constant"); a.signed_value=spec.implicit_const; a.has_signed_value=true; break;
                default: return fail(DwarfDieErrorCode::unsupported_form,"unsupported DWARF attribute form");
                }
                die.attributes.push_back(std::move(a));
            }
            result.dies.push_back(std::move(die)); ++unit.die_count;
            if (ai->second->has_children) parents.push_back(di);
        }
        if (!parents.empty()) return fail(DwarfDieErrorCode::truncated_input, "unterminated DIE child list");
        result.units.push_back(unit);
    }
    return result;
}
} // namespace cx::debug
