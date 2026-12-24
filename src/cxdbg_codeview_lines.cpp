// SPDX-License-Identifier: Apache-2.0
#include "cxdbg_codeview_lines.hpp"

#include <algorithm>
#include <limits>
#include <unordered_map>

namespace cx::debug {
namespace {
constexpr std::uint32_t kLines = 0xF2;
constexpr std::uint32_t kStringTable = 0xF3;
constexpr std::uint32_t kFileChecksums = 0xF4;
constexpr std::uint16_t kHasColumns = 1;

struct Reader {
    const std::uint8_t* p;
    std::size_t n;
    std::size_t pos = 0;
    bool take(std::size_t count, const std::uint8_t*& out) {
        if (count > n - pos) return false;
        out = p + pos; pos += count; return true;
    }
    bool u8(std::uint8_t& v) { const std::uint8_t* q; if (!take(1,q)) return false; v=q[0]; return true; }
    bool u16(std::uint16_t& v) { const std::uint8_t* q; if (!take(2,q)) return false; v=std::uint16_t(q[0]) | (std::uint16_t(q[1])<<8); return true; }
    bool u32(std::uint32_t& v) { const std::uint8_t* q; if (!take(4,q)) return false; v=std::uint32_t(q[0]) | (std::uint32_t(q[1])<<8) | (std::uint32_t(q[2])<<16) | (std::uint32_t(q[3])<<24); return true; }
};
CodeViewLineResult fail(CodeViewLineError e, std::size_t at, const char* message) {
    CodeViewLineResult r; r.error=e; r.error_offset=at; r.message=message; return r;
}
}

CodeViewLineResult parse_codeview_c13_lines(const std::uint8_t* bytes, std::size_t size,
                                             const CodeViewLimits& limits,
                                             std::span<const std::uint8_t> global_strings) {
    if (!bytes && size) return fail(CodeViewLineError::invalid_argument,0,"null artifact bytes");
    if (size > limits.max_bytes) return fail(CodeViewLineError::limit_exceeded,0,"artifact exceeds byte limit");
    Reader top{bytes,size};
    std::vector<std::pair<std::uint32_t,std::vector<std::uint8_t>>> sections;
    auto strings = global_strings;
    std::unordered_map<std::uint32_t,std::uint32_t> file_names;
    bool have_strings=false, have_checksums=false;
    std::size_t count=0;
    while (top.pos < top.n) {
        if (++count > limits.max_subsections) return fail(CodeViewLineError::limit_exceeded,top.pos,"too many subsections");
        const auto start=top.pos;
        std::uint32_t kind=0, len=0;
        if (!top.u32(kind) || !top.u32(len)) return fail(CodeViewLineError::truncated,start,"truncated subsection header");
        const std::uint8_t* payload;
        if (!top.take(len,payload)) return fail(CodeViewLineError::truncated,start,"truncated subsection payload");
        const auto padded=(std::size_t(len)+3u)&~std::size_t(3u);
        if (padded < len || !top.take(padded-len,payload)) return fail(CodeViewLineError::truncated,start,"truncated subsection padding");
        const auto data=bytes+start+8;
        if (kind==kStringTable) {
            if (have_strings) return fail(CodeViewLineError::malformed_subsection,start,"duplicate string table");
            if (len > limits.max_string_bytes) return fail(CodeViewLineError::limit_exceeded,start,"string table exceeds limit");
            strings = {data, len}; have_strings=true;
        } else if (kind==kFileChecksums) {
            if (have_checksums) return fail(CodeViewLineError::malformed_subsection,start,"duplicate file checksum table");
            Reader files{data,len};
            while (files.pos < files.n) {
                const auto offset = files.pos;
                if (file_names.size() >= limits.max_files)
                    return fail(CodeViewLineError::limit_exceeded,start+8+offset,"too many file records");
                std::uint32_t string_offset; std::uint8_t length, kind;
                const std::uint8_t* ignored;
                if (!files.u32(string_offset) || !files.u8(length) || !files.u8(kind) || !files.take(length,ignored))
                    return fail(CodeViewLineError::truncated,start+8+offset,"truncated file record");
                const auto pad=(4-files.pos%4)%4;
                if (!files.take(pad,ignored)) return fail(CodeViewLineError::truncated,start+8+offset,"truncated file record padding");
                file_names.emplace(static_cast<std::uint32_t>(offset),string_offset);
            }
            have_checksums=true;
        } else if (kind==kLines) {
            sections.emplace_back(kind,std::vector<std::uint8_t>(data,data+len));
        } else if (kind != 0xF1 && !(kind >= 0xF5 && kind <= 0xFD) && (kind & 0x80000000u)==0) {
            return fail(CodeViewLineError::unsupported_subsection,start,"unsupported required subsection");
        }
    }
    if (!have_strings && strings.empty()) return fail(CodeViewLineError::missing_string_table,0,"No local STRINGTABLE or PDB /names data");
    if (!have_checksums) return fail(CodeViewLineError::missing_file_checksums,0,"FILECHKSMS subsection is missing");
    CodeViewLineResult result;
    std::size_t total=0;
    for (const auto& item: sections) {
        Reader r{item.second.data(),item.second.size()};
        std::uint32_t contribution=0, code_size=0; std::uint16_t segment=0, flags=0;
        if (!r.u32(contribution)||!r.u16(segment)||!r.u16(flags)||!r.u32(code_size))
            return fail(CodeViewLineError::truncated,0,"truncated line contribution header");
        if (flags & ~kHasColumns) return fail(CodeViewLineError::unsupported_line_flags,0,"unsupported line flags");
        while (r.pos<r.n) {
            const auto block_at=r.pos;
            std::uint32_t name_offset=0, nlines=0, block_size=0;
            if (!r.u32(name_offset)||!r.u32(nlines)||!r.u32(block_size)) return fail(CodeViewLineError::truncated,block_at,"truncated file block header");
            if (block_size < 12 || block_size-12 > r.n-r.pos) return fail(CodeViewLineError::malformed_subsection,block_at,"invalid file block size");
            const auto block_end=block_at+block_size;
            const auto file = file_names.find(name_offset);
            if (file == file_names.end()) return fail(CodeViewLineError::missing_file_name,block_at,"file record offset is absent from FILECHKSMS");
            name_offset = file->second;
            if (name_offset>=strings.size()) return fail(CodeViewLineError::missing_file_name,block_at,"file name offset is outside the string table");
            auto nul=std::find(strings.begin()+name_offset,strings.end(),0);
            if (nul==strings.end()) return fail(CodeViewLineError::missing_file_name,block_at,"file name is not terminated");
            std::string path(reinterpret_cast<const char*>(strings.data()+name_offset),std::size_t(nul-(strings.begin()+name_offset)));
            if (path.empty()) return fail(CodeViewLineError::missing_file_name,block_at,"empty file name");
            if (nlines > limits.max_lines-total) return fail(CodeViewLineError::limit_exceeded,block_at,"too many line records");
            const auto col_bytes=(flags&kHasColumns)?std::size_t(nlines)*4:0;
            if (std::size_t(nlines) > (block_end-r.pos)/8 || col_bytes > block_end-r.pos-std::size_t(nlines)*8)
                return fail(CodeViewLineError::malformed_subsection,block_at,"line arrays exceed file block");
            struct Entry { std::uint32_t off,line; };
            std::vector<Entry> entries; entries.reserve(nlines);
            for (std::uint32_t i=0;i<nlines;++i) { std::uint32_t off,lf; if(!r.u32(off)||!r.u32(lf)) return fail(CodeViewLineError::truncated,block_at,"truncated line entry"); entries.push_back({off,lf&0x00ffffffu}); }
            std::vector<std::uint16_t> columns(nlines,1);
            std::vector<bool> column_known(nlines, false);
            if (flags&kHasColumns) for (std::uint32_t i=0;i<nlines;++i) { std::uint16_t a,b; if(!r.u16(a)||!r.u16(b)) return fail(CodeViewLineError::truncated,block_at,"truncated column entry"); columns[i]=a?a:1; column_known[i] = a != 0; }
            if (r.pos>block_end) return fail(CodeViewLineError::malformed_subsection,block_at,"file block overrun");
            for (std::uint32_t i=0;i<nlines;++i) {
                const auto& e=entries[i];
                if (e.off>code_size || (i+1< nlines && entries[i+1].off<e.off)) return fail(CodeViewLineError::malformed_subsection,block_at,"invalid line offset order or range");
                const auto end=(i+1<nlines)?entries[i+1].off:code_size;
                if (end<e.off || end-e.off>code_size-e.off) return fail(CodeViewLineError::malformed_subsection,block_at,"invalid line range");
                result.lines.push_back({segment,contribution+e.off,end-e.off,path,e.line,columns[i],column_known[i]});
            }
            total+=nlines;
            r.pos=block_end;
        }
    }
    return result;
}

CodeViewConversionResult codeview_lines_to_records(const std::vector<CodeViewLine>& lines,
 const std::vector<CodeViewSectionMapping>& mappings,const std::string& module) {
    CodeViewConversionResult out;
    if (module.empty()) { out.error=CodeViewLineError::invalid_argument; out.message="module identity is empty"; return out; }
    out.records.reserve(lines.size());
    for (std::size_t i=0;i<lines.size();++i) {
        const auto& line=lines[i]; out.line_index=i;
        if (!line.length || !line.line || !line.column || line.source_path.empty() ||
            std::uint64_t(line.section_offset)+line.length>std::numeric_limits<std::uint32_t>::max()+std::uint64_t(1)) {
            out.error=CodeViewLineError::malformed_subsection; out.message="invalid line record range or identity"; return out;
        }
        const CodeViewSectionMapping* found=nullptr;
        for (const auto& m:mappings) if (m.section==line.section) { if(found) { found=nullptr; break; } found=&m; }
        if (!found) { out.error=CodeViewLineError::missing_section_mapping; out.message="section mapping is missing or ambiguous"; return out; }
        if (std::uint64_t(line.section_offset)+line.length>found->size || found->rva>std::numeric_limits<std::uint64_t>::max()-line.section_offset) {
            out.error=CodeViewLineError::unmapped_section_range; out.message="line range is outside mapped section"; return out;
        }
        LineRecord record; record.module=module; record.section_offset=found->rva+line.section_offset;
        record.length=line.length; record.source_path=line.source_path; record.line=line.line; record.column=line.column;
        out.records.push_back(std::move(record));
    }
    out.line_index=lines.size(); return out;
}
} // namespace cx::debug
