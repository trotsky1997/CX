// SPDX-License-Identifier: Apache-2.0
#include "cxdbg_dwarf_lines.hpp"
#include "cxdbg_dwarf_line_v5.hpp"

#include <algorithm>
#include <limits>
#include <utility>

namespace cx::debug {
namespace {
struct Failure { DwarfLineErrorCode code; const char* text; };
struct Reader {
    const std::vector<std::uint8_t>& b; std::size_t p, end;
    void need(std::size_t n) { if (n > end - p) throw Failure{DwarfLineErrorCode::truncated_input, "truncated .debug_line data"}; }
    std::uint8_t u8() { need(1); return b[p++]; }
    std::uint16_t u16() { std::uint16_t x=u8(); x|=std::uint16_t(u8())<<8; return x; }
    std::uint32_t u32() { std::uint32_t x=0; for(int i=0;i<4;++i)x|=std::uint32_t(u8())<<(8*i); return x; }
    std::uint64_t uintn(unsigned n) { std::uint64_t x=0; for(unsigned i=0;i<n;++i)x|=std::uint64_t(u8())<<(8*i); return x; }
    std::uint64_t uleb() { std::uint64_t x=0; unsigned s=0; for(int i=0;i<10;++i){ auto c=u8(); if(s==63 && (c&0x7e)) throw Failure{DwarfLineErrorCode::malformed_program,"ULEB128 overflow"}; x|=std::uint64_t(c&127)<<s; if(!(c&128)) return x; s+=7; } throw Failure{DwarfLineErrorCode::malformed_program,"overlong ULEB128"}; }
    std::int64_t sleb() { std::uint64_t x=0; unsigned s=0; std::uint8_t c=0; for(int i=0;i<10;++i){c=u8(); x|=std::uint64_t(c&127)<<s; s+=7; if(!(c&128)){ if(s<64&&(c&64)) x|=(~std::uint64_t(0))<<s; return static_cast<std::int64_t>(x); }} throw Failure{DwarfLineErrorCode::malformed_program,"overlong SLEB128"}; }
    std::string str() { std::string s; for(;;){ auto c=u8(); if(!c)return s; s.push_back(static_cast<char>(c)); } }
};
struct File { std::string name; std::uint64_t dir=0; };
std::string path_for(const std::vector<std::string>& dirs, const std::vector<File>& files,
                     std::uint64_t file, bool zero_based) {
    if (!zero_based && file == 0) return {};
    const auto file_index = zero_based ? file : file - 1;
    if (file_index >= files.size()) return {};
    const auto& entry = files[static_cast<std::size_t>(file_index)];
    const auto& name = entry.name;
    if (name.empty() || name.front() == '/' || name.front() == '\\' ||
        (name.size() > 2 && name[1] == ':' && (name[2] == '/' || name[2] == '\\')))
        return name;
    if (!zero_based && entry.dir == 0) return name;
    const auto dir_index = zero_based ? entry.dir : entry.dir - 1;
    if (dir_index >= dirs.size() || dirs[static_cast<std::size_t>(dir_index)].empty()) return name;
    return dirs[static_cast<std::size_t>(dir_index)] + "/" + name;
}
}
DwarfLineResult parse_dwarf_line(const std::vector<std::uint8_t>& section,std::uint8_t address_size,std::size_t max_units,std::size_t max_ranges,
                                 std::span<const std::uint8_t> line_strings,
                                 std::span<const std::uint8_t> debug_strings) {
    DwarfLineResult out;
    auto fail=[&](DwarfLineErrorCode c,const char* m){out.error=c;out.message=m;out.ranges.clear();};
    if(address_size!=1&&address_size!=2&&address_size!=4&&address_size!=8){fail(DwarfLineErrorCode::invalid_address_size,"address_size must be 1, 2, 4, or 8");return out;}
    try {
        Reader all{section,0,section.size()}; std::size_t units=0;
        while(all.p<all.end) {
            if(++units>max_units) throw Failure{DwarfLineErrorCode::resource_limit,"too many line units"};
            const auto start=all.p; all.need(4); const auto length=all.u32();
            if(length==0||length>all.end-all.p) throw Failure{DwarfLineErrorCode::invalid_unit_length,"invalid DWARF32 line-unit length"};
            const auto unit_end=all.p+length; Reader r{section,all.p,unit_end}; all.p=unit_end;
            const auto version = r.u16();
            if (version < 2 || version > 5)
                throw Failure{DwarfLineErrorCode::unsupported_version, "unsupported DWARF line-table version"};
            auto unit_address_size = address_size;
            if (version == 5) {
                unit_address_size = r.u8();
                if (unit_address_size != 1 && unit_address_size != 2 && unit_address_size != 4 && unit_address_size != 8)
                    throw Failure{DwarfLineErrorCode::invalid_address_size, "invalid DWARF 5 line-table address size"};
                if (r.u8() != 0)
                    throw Failure{DwarfLineErrorCode::unsupported_version, "segmented DWARF 5 line addresses are unsupported"};
            }
            const auto header_length=r.u32(); if(header_length>r.end-r.p) throw Failure{DwarfLineErrorCode::truncated_input,"truncated line-table prologue"};
            const auto prologue_end=r.p+header_length;
            Reader h{section,r.p,prologue_end}; r.p=prologue_end;
            const auto min_insn=h.u8(); const auto max_ops=version>=4?h.u8():1; const auto default_stmt=h.u8()!=0;
            const auto line_base=static_cast<std::int8_t>(h.u8()); const auto line_range=h.u8(); const auto opcode_base=h.u8();
            if(!min_insn||!max_ops||!line_range||!opcode_base) throw Failure{DwarfLineErrorCode::malformed_program,"invalid line-table prologue parameters"};
            std::vector<std::uint8_t> operand_lengths(opcode_base); for(unsigned i=1;i<opcode_base;++i) operand_lengths[i]=h.u8();

            std::vector<std::string> dirs;
            std::vector<File> files;
            if (version == 5) {
                auto tables = line_v5::decode(std::span(section).subspan(h.p, h.end - h.p),
                                              line_strings, debug_strings, 4);
                if (!tables) throw Failure{DwarfLineErrorCode::malformed_program, "unsupported or malformed DWARF 5 path table"};
                dirs = std::move(tables->directories);
                files.reserve(tables->files.size());
                for (auto& [name, dir] : tables->files) files.push_back({std::move(name), dir});
            } else {
                while (h.p < h.end) {
                    auto directory = h.str();
                    if (directory.empty()) break;
                    dirs.push_back(std::move(directory));
                }
                while (h.p < h.end) {
                    auto name = h.str();
                    if (name.empty()) break;
                    files.push_back({std::move(name), h.uleb()});
                    (void)h.uleb();
                    (void)h.uleb();
                }
                if (h.p != h.end) throw Failure{DwarfLineErrorCode::malformed_program, "malformed line-table prologue"};
            }
            std::uint64_t address=0,op_index=0,file=1; std::int64_t line=1; std::uint32_t column=0; bool stmt=default_stmt;
            struct Pending { std::uint64_t address; std::string path; std::uint32_t line,column; bool valid; } prev{};
            auto emit=[&](bool end_sequence){
                const auto path=path_for(dirs,files,file,version==5); const bool valid=!path.empty()&&line>0&&line<=std::numeric_limits<std::uint32_t>::max();
                if(prev.valid&&address>prev.address){ if(out.ranges.size()>=max_ranges) throw Failure{DwarfLineErrorCode::resource_limit,"too many line ranges"}; out.ranges.push_back({prev.address,address,prev.path,prev.line,prev.column,start}); }
                if(end_sequence) prev={}; else prev={address,path,static_cast<std::uint32_t>(valid?line:0),column,valid};
            };
            auto advance_ops=[&](std::uint64_t n){ const auto total=op_index+n; const auto inc=total/max_ops; if(inc>std::numeric_limits<std::uint64_t>::max()/min_insn||address>std::numeric_limits<std::uint64_t>::max()-inc*min_insn) throw Failure{DwarfLineErrorCode::malformed_program,"address overflow"}; address+=inc*min_insn; op_index=total%max_ops; };
            while(r.p<r.end){
                const auto op=r.u8();
                if(op==0){ const auto n=r.uleb(); if(n==0||n>r.end-r.p) throw Failure{DwarfLineErrorCode::malformed_program,"invalid extended opcode length"}; const auto e=r.p+static_cast<std::size_t>(n); const auto sub=r.u8();
                    if(sub==2){ if(e-r.p!=unit_address_size) throw Failure{DwarfLineErrorCode::malformed_program,"set_address has wrong operand size"}; address=r.uintn(unit_address_size); op_index=0; }
                    else if(sub==1){ emit(true); address=0;op_index=0;file=1;line=1;column=0;stmt=default_stmt; }
                    else if(sub==3 && version<5){ Reader x{section,r.p,e}; File f; f.name=x.str(); f.dir=x.uleb(); (void)x.uleb(); (void)x.uleb(); if(x.p!=e||f.name.empty()) throw Failure{DwarfLineErrorCode::malformed_program,"malformed define_file"}; files.push_back(std::move(f)); }
                    r.p=e; continue;
                }
                if(op>=opcode_base){ const auto adjusted=op-opcode_base; advance_ops(adjusted/line_range); line+=line_base+adjusted%line_range; emit(false); continue; }
                switch(op){
                case 1: emit(false); break;
                case 2: advance_ops(r.uleb()); break;
                case 3: line+=r.sleb(); break;
                case 4: file=r.uleb(); break;
                case 5: { auto v=r.uleb(); column=v<=UINT32_MAX?static_cast<std::uint32_t>(v):0; break; }
                case 6: stmt=!stmt; break; case 7: case 10: case 11: break;
                case 8: advance_ops((255-opcode_base)/line_range); break;
                case 9: address+=r.u16(); op_index=0; break;
                case 12: (void)r.uleb(); break;
                default: for(unsigned i=0;i<operand_lengths[op];++i)(void)r.uleb(); break;
                }
            }
            (void)start;
        }
    } catch(const Failure& e){ fail(e.code,e.text); } catch(...){ fail(DwarfLineErrorCode::malformed_program,"malformed .debug_line data"); }
    return out;
}
} // namespace cx::debug
