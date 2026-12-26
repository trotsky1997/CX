// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cxrt.hpp"
#include <cstdio>
#include <cstddef>

namespace cxrt::detail {
// The real cgroup v2 text interface has bounded scalar tokens. Read at
// most this fixed extent; a full buffer cannot establish exact EOF and
// is refused. No heap owned by the parser and no generic scanf facade.
struct CgroupText {
    unsigned char bytes[64]{};
    std::size_t count=0;
};
enum class CgroupValue { invalid,number,unlimited };

static inline bool cgroup_space(unsigned char c) noexcept {
    return c==' ' || c=='\t' || c=='\n' || c=='\r' || c=='\f' || c=='\v';
}
static inline void skip_cgroup_space(const CgroupText& text,std::size_t& i) noexcept {
    while(i<text.count && cgroup_space(text.bytes[i]))++i;
}

// A successful token alone may be followed by another token. Callers
// require the exact single/pair grammar and only publish complete parses.
static inline CgroupValue cgroup_token(const CgroupText& text,std::size_t& i,
        std::uint64_t& result) noexcept {
    if(text.count>=sizeof text.bytes)return CgroupValue::invalid;
    skip_cgroup_space(text,i);
    if(i==text.count)return CgroupValue::invalid;
    if(text.count-i>=3 && text.bytes[i]=='m' && text.bytes[i+1]=='a' && text.bytes[i+2]=='x') {
        i+=3;
        return i==text.count || cgroup_space(text.bytes[i]) ? CgroupValue::unlimited : CgroupValue::invalid;
    }
    const auto begin=i;
    std::uint64_t value=0;
    constexpr std::uint64_t maximum=18446744073709551615ull;
    while(i<text.count) {
        const auto c=text.bytes[i];
        if(c<'0'||c>'9')break;
        const auto digit=static_cast<std::uint64_t>(c-'0');
        if(value>(maximum-digit)/10)return CgroupValue::invalid;
        value=value*10+digit;
        ++i;
    }
    if(begin==i || (i!=text.count&&!cgroup_space(text.bytes[i])))
        return CgroupValue::invalid;
    result=value;
    return CgroupValue::number;
}
static inline CgroupValue parse_cgroup_scalar(const CgroupText& text,
        std::uint64_t& result) noexcept {
    std::size_t i=0;
    std::uint64_t value=0;
    const auto kind=cgroup_token(text,i,value);
    if(kind==CgroupValue::invalid)return kind;
    skip_cgroup_space(text,i);
    if(i!=text.count)return CgroupValue::invalid;
    if(kind==CgroupValue::number)result=value;
    return kind;
}
static inline CgroupValue parse_cgroup_cpu(const CgroupText& text,
        std::uint64_t& quota,std::uint64_t& period) noexcept {
    std::size_t i=0;
    std::uint64_t q=0,p=0;
    const auto first=cgroup_token(text,i,q);
    if(first==CgroupValue::invalid || cgroup_token(text,i,p)!=CgroupValue::number)
        return CgroupValue::invalid;
    skip_cgroup_space(text,i);
    if(i!=text.count)return CgroupValue::invalid;
    if(first==CgroupValue::number){quota=q;period=p;}
    return first;
}

static inline bool read_cgroup_text(const char* path,CgroupText& result) noexcept {
    std::FILE* file=nullptr;
    // SAFETY: the original caller supplies the fixed read-only controller
    // leaf, or the task-owned fixture leaf; this scope owns the FILE.
    [[cx::unsafe("ffi")]] { file=std::fopen(path,"r"); }
    if(!file)return false;
    CgroupText candidate{};
    bool valid=false;
    // SAFETY: exact initialized stack extent, counted fread with size1;
    // FILE remains live through ferror/feof, no variadic pointer contract.
    [[cx::unsafe("ffi")]] {
        candidate.count=std::fread(candidate.bytes,1,sizeof candidate.bytes,file);
        valid=candidate.count<sizeof candidate.bytes && !std::ferror(file) && std::feof(file);
    }
    // SAFETY: this is the sole close of the successfully opened FILE.
    [[cx::unsafe("ffi")]] { std::fclose(file); }
    if(!valid)return false;
    result=candidate;
    return true;
}

// The production caller retains the exact original cgroup v2 leaf paths.
// No ambient hierarchy discovery, fallback to guessed values, or mutation.
static inline void apply_cgroup_limits(Limits& limits,const char* memory_max,
        const char* memory_current,const char* cpu_max) noexcept {
    CgroupText text{};
    std::uint64_t cap=0,used=0;
    if(read_cgroup_text(memory_max,text) && parse_cgroup_scalar(text,cap)==CgroupValue::number) {
        if(read_cgroup_text(memory_current,text))
            (void)parse_cgroup_scalar(text,used);
        const auto remaining=cap-(used<cap?used:cap);
        if(remaining<limits.memory)limits.memory=remaining;
    }
    if(read_cgroup_text(cpu_max,text)) {
        std::uint64_t quota=0,period=0;
        if(parse_cgroup_cpu(text,quota,period)==CgroupValue::number) {
            limits.quota=quota;
            limits.period=period;
        }
    }
}
} // namespace cxrt::detail
