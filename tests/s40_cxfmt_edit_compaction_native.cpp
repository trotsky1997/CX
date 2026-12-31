// SPDX-License-Identifier: Apache-2.0
#include "../src/cxfmt_retain_edits.hpp"
#include <cx/native_output_api.hpp>

using cx::fmt::Edit;
using cx::fmt::ByteRange;
using cx::fmt::detail::erase_matching_edits;

bool marker(char c) {
    auto& out = cx::native::standard_output();
    return cx::native::output_write(out,&c,1) && cx::native::output_flush(out);
}
void add(std::vector<Edit>& edits,std::size_t begin,std::size_t end,char id) {
    const char bytes[3]={id,'\0',static_cast<char>(0xff)};
    edits.push_back(Edit{ByteRange{begin,end},std::string(bytes,3)});
}
bool matches(const Edit& edit,std::size_t begin,std::size_t end,char id,const char* owner) {
    return edit.range.begin==begin && edit.range.end==end &&
        edit.replacement.data()==owner && edit.replacement.size()==3 &&
        edit.replacement[0]==id && edit.replacement[1]=='\0' &&
        static_cast<unsigned char>(edit.replacement[2])==255;
}
int main() {
    unsigned calls=0;
    {
        std::vector<Edit> edits;
        if(!marker('B'))return 1;
        erase_matching_edits(edits,[&](const Edit&){++calls;return true;});
        if(!marker('E') || calls || !edits.empty())return 2;
    }
    {
        std::vector<Edit> edits;
        edits.reserve(3);
        add(edits,2,4,'A');add(edits,2,4,'B');add(edits,4,5,'C');
        const auto* storage=edits.data();const auto capacity=edits.capacity();
        const char* a=edits[0].replacement.data();
        const char* b=edits[1].replacement.data();
        const char* c=edits[2].replacement.data();
        const ByteRange bounds{2,6};
        calls=0;bool order=true;
        if(!marker('B'))return 3;
        erase_matching_edits(edits,[&](const Edit& edit){
            if(edit.replacement[0]!=static_cast<char>('A'+calls)) order=false;
            ++calls;return edit.range.begin < bounds.begin || edit.range.end > bounds.end;
        });
        if(!marker('E') || !order || calls!=3 || edits.size()!=3 ||
           edits.capacity()!=capacity || edits.data()!=storage ||
           !matches(edits[0],2,4,'A',a) || !matches(edits[1],2,4,'B',b) ||
           !matches(edits[2],4,5,'C',c))return 4;
        calls=0;order=true;const std::size_t finish=2;
        if(!marker('B'))return 5;
        erase_matching_edits(edits,[&](const Edit& edit){
            if(edit.replacement[0]!=static_cast<char>('A'+calls))order=false;
            ++calls;return edit.range.begin==finish;
        });
        if(!marker('E') || !order || calls!=3 || edits.size()!=1 ||
           edits.capacity()!=capacity || edits.data()!=storage ||
           !matches(edits[0],4,5,'C',c))return 6;
    }
    {
        std::vector<Edit> edits;
        edits.reserve(3);
        add(edits,2,3,'A');add(edits,2,4,'B');add(edits,2,5,'C');
        const auto* storage=edits.data();const auto capacity=edits.capacity();
        calls=0;bool order=true;const std::size_t finish=2;
        if(!marker('B'))return 7;
        erase_matching_edits(edits,[&](const Edit& edit){
            if(edit.replacement[0]!=static_cast<char>('A'+calls))order=false;
            ++calls;return edit.range.begin==finish;
        });
        if(!marker('E') || !order || calls!=3 || !edits.empty() ||
           edits.capacity()!=capacity || edits.data()!=storage)return 8;
    }
    {
        std::vector<Edit> edits;
        edits.reserve(6);
        add(edits,0,2,'A');add(edits,2,4,'B');add(edits,2,4,'C');
        add(edits,4,5,'D');add(edits,5,6,'E');add(edits,6,7,'F');
        const auto* storage=edits.data();const auto capacity=edits.capacity();
        const char* b=edits[1].replacement.data();
        const char* c=edits[2].replacement.data();
        const char* d=edits[3].replacement.data();
        const char* e=edits[4].replacement.data();
        const ByteRange bounds{2,6};
        calls=0;bool order=true;
        if(!marker('B'))return 9;
        erase_matching_edits(edits,[&](const Edit& edit){
            if(edit.replacement[0]!=static_cast<char>('A'+calls))order=false;
            ++calls;return edit.range.begin < bounds.begin || edit.range.end > bounds.end;
        });
        if(!marker('E') || !order || calls!=6 || edits.size()!=4 ||
           edits.capacity()!=capacity || edits.data()!=storage ||
           !matches(edits[0],2,4,'B',b) || !matches(edits[1],2,4,'C',c) ||
           !matches(edits[2],4,5,'D',d) || !matches(edits[3],5,6,'E',e))return 10;
    }
    return 42;
}
