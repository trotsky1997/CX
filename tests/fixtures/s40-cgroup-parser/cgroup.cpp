#include "cgroup_limits.hpp"

using U=std::uint64_t;
using namespace cxrt;
using namespace cxrt::detail;
constexpr U maximum=18446744073709551615ull;
static CgroupText text(const char* source) noexcept {
    CgroupText t{};
    while(t.count<sizeof t.bytes && source[t.count]) {
        t.bytes[t.count]=static_cast<unsigned char>(source[t.count]);
        ++t.count;
    }
    return t;
}
static bool scalar(const char* literal,CgroupValue expected,U value) noexcept {
    U out=77;
    const auto kind=parse_cgroup_scalar(text(literal),out);
    return kind==expected && out==(expected==CgroupValue::number?value:77);
}
static bool cpu(const char* literal,CgroupValue expected,U q,U p) noexcept {
    U quota=77,period=88;
    const auto kind=parse_cgroup_cpu(text(literal),quota,period);
    return kind==expected && quota==(kind==CgroupValue::number?q:77) &&
        period==(kind==CgroupValue::number?p:88);
}
static bool file_case(const char* cap,const char* used,const char* cpu_path,
        U memory,U quota,U period) noexcept {
    Limits limits{8,2000,77,88};
    apply_cgroup_limits(limits,cap,used,cpu_path);
    return limits.processors==8 && limits.memory==memory &&
        limits.quota==quota && limits.period==period;
}
int main() {
    constexpr auto invalid=CgroupValue::invalid;
    constexpr auto number=CgroupValue::number;
    constexpr auto unlimited=CgroupValue::unlimited;
    if(!scalar("0",number,0) || !scalar("1\n",number,1) ||
       !scalar(" 00042 \t\n",number,42) ||
       !scalar("18446744073709551615",number,maximum) ||
       !scalar("18446744073709551616",invalid,0) ||
       !scalar("99999999999999999999",invalid,0) ||
       !scalar("",invalid,0) || !scalar(" \t\n",invalid,0) ||
       !scalar("max\n",unlimited,0) || !scalar("maximum",invalid,0) ||
       !scalar("-1",invalid,0) || !scalar("+1",invalid,0) ||
       !scalar("12junk",invalid,0) || !scalar("12 34",invalid,0))
        return 1;
    if(!cpu("150000 100000\n",number,150000,100000) ||
       !cpu("max 100000\n",unlimited,0,0) ||
       !cpu("0 0",number,0,0) || !cpu("42\t17",number,42,17) ||
       !cpu("1",invalid,0,0) || !cpu("1 max",invalid,0,0) ||
       !cpu("1 18446744073709551616",invalid,0,0) ||
       !cpu("1 2 3",invalid,0,0) ||
       !cpu("18446744073709551615 1",number,maximum,1))
        return 2;
    CgroupText nul{};nul.count=3;nul.bytes[0]='1';nul.bytes[1]=0;nul.bytes[2]='2';
    U preserved=77;
    if(parse_cgroup_scalar(nul,preserved)!=invalid || preserved!=77)
        return 3;
    CgroupText full{};full.count=64;
    if(parse_cgroup_scalar(full,preserved)!=invalid || preserved!=77)return 4;
    if(!file_case("valid/memory.max","valid/memory.current","valid/cpu.max",700,150000,100000) ||
       !file_case("unlimited/memory.max","unlimited/memory.current","unlimited/cpu.max",2000,77,88) ||
       !file_case("overused/memory.max","overused/memory.current","overused/cpu.max",0,77,88) ||
       !file_case("missing-current/memory.max","missing-current/memory.current","missing-current/cpu.max",1000,5,3) ||
       !file_case("malformed/memory.max","malformed/memory.current","malformed/cpu.max",2000,77,88) ||
       !file_case("oversize/memory.max","oversize/memory.current","oversize/cpu.max",2000,77,88) ||
       !file_case("absent/memory.max","absent/memory.current","absent/cpu.max",2000,77,88) ||
       !file_case("invalid-current/memory.max","invalid-current/memory.current","invalid-current/cpu.max",1000,0,0))
        return 5;
    CgroupText held=text("42");
    if(read_cgroup_text("oversize/memory.max",held)||held.count!=2||held.bytes[0]!='4'||
       read_cgroup_text("absent/memory.max",held)||held.count!=2)
        return 6;
    return 42;
}
