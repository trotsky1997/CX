// SPDX-License-Identifier: Apache-2.0
#include "cxdbg_dwarf_ranges.hpp"

#include <limits>

namespace cx::debug {
namespace {
struct Reader {
    const std::vector<std::uint8_t>& b;
    std::size_t p;
    DwarfRangeEndian endian;
    bool take(std::uint8_t n, std::uint64_t& v) {
        if (n > 8 || p > b.size() || n > b.size() - p) return false;
        v = 0;
        if (endian == DwarfRangeEndian::little) {
            for (std::uint8_t i=0;i<n;++i) v |= std::uint64_t(b[p++]) << (8*i);
        } else {
            for (std::uint8_t i=0;i<n;++i) v = (v << 8) | b[p++];
        }
        return true;
    }
    bool uleb(std::uint64_t& v) {
        v=0; unsigned shift=0;
        for (unsigned i=0;i<10;++i) {
            if (p>=b.size()) return false;
            const auto c=b[p++];
            if (shift==63 && (c&0x7e)) return false;
            v |= std::uint64_t(c&0x7f) << shift;
            if (!(c&0x80)) return true;
            shift += 7;
        }
        return false;
    }
};
DwarfRangeResult fail(DwarfRangeErrorCode c, const char* m) { DwarfRangeResult r; r.error=c; r.message=m; return r; }
bool add(std::uint64_t a,std::uint64_t b,std::uint64_t& out) { if (b>UINT64_MAX-a) return false; out=a+b; return true; }
bool push(DwarfRangeResult& r,std::uint64_t a,std::uint64_t z,std::size_t max) {
    if (z<a) return false;
    if (a==z) return true;
    if (r.ranges.size()>=max) return false;
    r.ranges.push_back({a,z}); return true;
}
}
DwarfRangeResult parse_dwarf_ranges(const std::vector<std::uint8_t>& s,std::size_t off,std::uint8_t as,DwarfRangeEndian e,std::uint64_t base,std::size_t max) {
    if (as!=1&&as!=2&&as!=4&&as!=8) return fail(DwarfRangeErrorCode::invalid_address_size,"address size must be 1, 2, 4, or 8");
    Reader r{s,off,e}; DwarfRangeResult out; const auto marker=as==8?UINT64_MAX:((std::uint64_t(1)<<(as*8))-1);
    for (;;) { std::uint64_t a,z; if(!r.take(as,a)||!r.take(as,z)) return fail(DwarfRangeErrorCode::truncated_input,"truncated legacy range entry");
        if(a==0&&z==0) return out;
        if(a==marker) { base=z; continue; }
        std::uint64_t lo,hi; if(!add(base,a,lo)||!add(base,z,hi)) return fail(DwarfRangeErrorCode::address_overflow,"range address overflow");
        if(hi<lo) return fail(DwarfRangeErrorCode::malformed_entry,"range end precedes start");
        if(!push(out,lo,hi,max)) return fail(DwarfRangeErrorCode::resource_limit,"range limit exceeded");
    }
}
DwarfRangeResult parse_dwarf_rnglists(const std::vector<std::uint8_t>& s,std::size_t off,std::uint8_t as,DwarfRangeEndian e,std::uint64_t base,const DwarfAddressIndexResolver& resolve,std::size_t max) {
    if(as!=1&&as!=2&&as!=4&&as!=8) return fail(DwarfRangeErrorCode::invalid_address_size,"address size must be 1, 2, 4, or 8");
    Reader r{s,off,e}; DwarfRangeResult out;
    auto index=[&](std::uint64_t i,std::uint64_t& a){return resolve&&resolve(i,a);};
    for(;;) { if(r.p>=s.size()) return fail(DwarfRangeErrorCode::truncated_input,"missing range-list terminator"); auto op=s[r.p++]; std::uint64_t a,z;
        if(op==0) return out;
        if(op==5) { if(!r.take(as,base)) return fail(DwarfRangeErrorCode::truncated_input,"truncated base address"); continue; }
        if(op==6) { if(!r.uleb(a)||!r.take(as,base)) return fail(DwarfRangeErrorCode::truncated_input,"truncated indexed base address"); if(!index(a,base)) return fail(DwarfRangeErrorCode::address_index_unresolved,"address index unresolved"); continue; }
        if(op==4) { if(!r.uleb(a)||!r.uleb(z)) return fail(DwarfRangeErrorCode::truncated_input,"truncated offset pair"); if(!add(base,a,a)||!add(base,z,z)) return fail(DwarfRangeErrorCode::address_overflow,"range address overflow"); }
        else if(op==7) { std::uint64_t i,j; if(!r.uleb(i)||!r.uleb(j)) return fail(DwarfRangeErrorCode::truncated_input,"truncated indexed range"); if(!index(i,a)||!index(j,z)) return fail(DwarfRangeErrorCode::address_index_unresolved,"address index unresolved"); }
        else if(op==8) { if(!r.uleb(a)||!r.uleb(z)) return fail(DwarfRangeErrorCode::truncated_input,"truncated indexed start-length"); if(!index(a,a)||!add(a,z,z)) return fail(DwarfRangeErrorCode::address_index_unresolved,"address index unresolved or overflow"); }
        else if(op==2) { if(!r.take(as,a)||!r.take(as,z)) return fail(DwarfRangeErrorCode::truncated_input,"truncated start-end range"); }
        else if(op==3) { if(!r.take(as,a)||!r.uleb(z)) return fail(DwarfRangeErrorCode::truncated_input,"truncated start-length range"); if(!add(a,z,z)) return fail(DwarfRangeErrorCode::address_overflow,"range address overflow"); }
        else return fail(DwarfRangeErrorCode::malformed_entry,"unsupported range-list opcode");
        if(!push(out,a,z,max)) return fail(z<a?DwarfRangeErrorCode::malformed_entry:DwarfRangeErrorCode::resource_limit,"invalid range or range limit exceeded");
    }
}
} // namespace cx::debug
