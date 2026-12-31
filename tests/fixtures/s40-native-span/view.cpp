#include <span>
#include <array>
#include "result_format.hpp"
struct FormatResult { std::size_t written; std::size_t required; };
static int total(std::span<const int> input) { return input.front() + input.back(); }
int main() {
    if (total(std::array<int,2>{{17,25}}) != 42) return 17;
    int owner[8]={0,1,2,3,4,5,6,7};
    std::span<int,8> fixed(owner);
    std::span<const int> readonly(fixed);
    std::span<int> full(owner);
    std::span<int> empty;
    auto tail=empty.subspan(0,0);
    if(!tail.empty() || tail.data()!=nullptr || tail.begin()!=tail.end())return 1;
    if(fixed.size()!=8 || fixed.size_bytes()!=32 || full.end()!=owner+8)return 2;
    if(readonly[7]!=7 || readonly.data()!=owner)return 3;
    for(unsigned first=0;first<=8;++first) {
        for(unsigned count=0;count<=8-first;++count) {
            std::span<int> slice;
            if(!full.try_subspan(first,count,slice) || slice.size()!=count || slice.data()!=owner+first)return 4;
            auto standard=full.subspan(first,count);
            if(standard.data()!=slice.data() || standard.size()!=slice.size())return 5;
            if(count) {
                int* element=nullptr;
                if(!slice.try_at(count-1,element) || element!=owner+first+count-1)return 6;
                *element+=1;
                *element-=1;
            }
            int* prior=owner;
            if(slice.try_at(count,prior) || prior!=owner)return 7;
            std::span<int> preserved=full;
            if(full.try_subspan(first,9-first,preserved) || preserved.data()!=owner || preserved.size()!=8)return 8;
        }
    }
    std::span<int> preserved=full;
    if(full.try_subspan(9,0,preserved)||preserved.data()!=owner||preserved.size()!=8)return 9;
    if(std::span<int>::try_from(nullptr,1,preserved)||preserved.data()!=owner||preserved.size()!=8)return 10;
    if(std::span<int>::try_from(owner,static_cast<std::size_t>(-1),preserved)||preserved.data()!=owner||preserved.size()!=8)return 11;
    if(std::span<int,8>::try_from(owner,7,fixed)||fixed.size()!=8||fixed.data()!=owner)return 12;
    if(full.subspan(8).data()!=owner+8||!full.subspan(8).empty())return 13;
    std::array<int,4> array={{5,6,7,8}};
    std::span<int,4> av(array);
    av[2]=42;
    const std::array<int,4>& const_array=array;
    std::span<const int,4> cv(const_array);
    if(cv[2]!=42||array[2]!=42)return 14;
    const char code[]="cx.core.overflow";
    const char opening[]=" [";
    const char operation[]="try_mul";
    const char closing[]="]";
    // Same actual byte-copy kernel as Error::format_into; the actual
    // string_view caller is still its own future prerequisite.
    const std::array<std::span<const char>,4> parts={{
        std::span<const char>(code,16),
        std::span<const char>(opening,2),
        std::span<const char>(operation,7),
        std::span<const char>(closing,1)
    }};
    const char want[]="cx.core.overflow [try_mul]";
    for(unsigned cap=0;cap<=32;++cap) {
        char output[32];
        for(unsigned i=0;i<32;++i)output[i]='!';
        std::span<char> view(output,cap);
        FormatResult n{};
        cx::detail::format_parts(view,parts,n);
        const unsigned written=cap<26?cap:26;
        if(n.required!=26||n.written!=written)return 15;
        for(unsigned i=0;i<32;++i)if(output[i]!=(i<written?want[i]:'!'))return 16;
    }
    return 42;
}
