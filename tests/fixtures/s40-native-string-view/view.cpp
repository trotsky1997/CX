#include <string_view>
#include <string>
#include "result.hpp"

static_assert(std::string_view("cx.core").size()==7);
static_assert(cx::Error::overflow().code().size()==16);
static_assert(cx::Error::invalid_shift().domain()=="cx.core");
static_assert(cx::Error::division_by_zero(cx::CoreOperation::try_div).operation()=="try_div");
static_assert(std::string_view("ab").compare("ac")<0);

int main() {
    const char* codes[]={"cx.core.out_of_range","cx.core.overflow","cx.core.division_by_zero","cx.core.invalid_shift"};
    const char* operations[]={"","Bounded::make","try_cast","try_add","try_sub","try_mul","try_div","try_mod","try_shl","try_at","slice","try_shr"};
    for(unsigned k=0;k<4;++k) {
        for(unsigned op=0;op<12;++op) {
            const cx::Error error(static_cast<cx::ErrorCode>(k),static_cast<cx::CoreOperation>(op));
            const std::string_view code(codes[k]), operation(operations[op]);
            if(error.code()!=code||error.operation()!=operation||error.domain()!="cx.core")return 1;
            const std::size_t total=code.size()+(op?operation.size()+3:0);
            const std::size_t capacities[]={0,1,total-1,total,64};
            for(unsigned c=0;c<5;++c) {
                char bytes[64];
                for(unsigned i=0;i<64;++i)bytes[i]='!';
                const auto result=error.format_into(std::span<char>(bytes,capacities[c]));
                const auto written=capacities[c]<total?capacities[c]:total;
                if(result.written!=written||result.required!=total)return 2;
                for(std::size_t i=0;i<64;++i) {
                    char expected='!';
                    if(i<written) {
                        if(i<code.size())expected=code[i];
                        else if(i==code.size())expected=' ';
                        else if(i==code.size()+1)expected='[';
                        else if(i<total-1)expected=operation[i-code.size()-2];
                        else expected=']';
                    }
                    if(bytes[i]!=expected)return 3;
                }
            }
        }
    }
    const char binary[]={'A','\0','B',static_cast<char>(255),'C'};
    std::string_view full(binary,5);
    for(unsigned first=0;first<=5;++first) {
        for(unsigned count=0;count<=6;++count) {
            std::string_view view;
            const unsigned remain=5-first, expected=count<remain?count:remain;
            if(!full.try_substr(first,count,view)||view.data()!=binary+first||view.size()!=expected)return 4;
            char prior='!';
            if(view.try_read(expected,prior)||prior!='!')return 5;
            for(unsigned i=0;i<expected;++i) {
                if(!view.try_read(i,prior)||prior!=binary[first+i])return 6;
            }
        }
    }
    std::string_view keep=full;
    if(full.try_substr(6,0,keep)||keep.data()!=binary||keep.size()!=5)return 7;
    if(std::string_view::try_from(nullptr,1,keep)||keep.data()!=binary||keep.size()!=5)return 8;
    if(std::string_view::try_from(binary,static_cast<std::size_t>(-1),keep)||keep.data()!=binary||keep.size()!=5)return 9;
    if(keep.try_remove_prefix(6)||keep.try_remove_suffix(6)||keep.size()!=5)return 10;
    keep.remove_prefix(2);
    keep.remove_suffix(1);
    if(keep.size()!=2||keep[0]!='B'||static_cast<unsigned char>(keep[1])!=255)return 11;
    if(full.compare(std::string_view(binary,2))<=0||std::string_view(binary+3,1).compare("z")<=0)return 12;
    std::string_view empty;
    if(!empty.try_substr(0,std::string_view::npos,keep)||!keep.empty()||keep.data()!=nullptr||keep.begin()!=keep.end())return 13;
    // Header coexistence, not an allocating string workload. An actual
    // empty owning string uses its already selected empty storage.
    const std::string owner;
    std::string_view borrowed(owner.data(),owner.size());
    if(!borrowed.empty())return 14;
    const std::u16string_view units(u"x\0\U0001F603",4);
    if(units.size()!=4||units.find(u'\0')!=1||units[2]!=0xd83d||units[3]!=0xde03)return 15;
    const std::u32string_view points(U"x\0\U0001F603",3);
    if(points.size()!=3||!points.ends_with(U"\U0001F603")||points.back()!=0x1f603)return 16;
    const std::wstring_view wide(L"a\0z",3);
    if(wide.find_last_not_of(L"z")!=1||wide.find(L"az")!=std::wstring_view::npos)return 17;
    const std::u8string_view bytes(u8"\U0001F603");
    if(bytes.size()!=4||bytes[0]!=0xf0||bytes[3]!=0x83)return 18;
    return 42;
}
