// SPDX-License-Identifier: Apache-2.0
#include <iterator>
#include <algorithm>
#include <vector>
#include <string>
#include <stdexcept>
#include <utility>
#include <type_traits>
#include <cstddef>

struct Counted {
    using value_type=int;
    int attempts, copies, moves, size;
    int values[8];
    bool fail;
    Counted* operator&(){return nullptr;} // true addressof is required
    void push_back(const int& item) {
        ++attempts;
        if(fail)throw std::length_error("counted append refused");
        values[size++]=item;++copies;
    }
    void push_back(int&& item) {
        ++attempts;
        if(fail)throw std::length_error("counted append refused");
        values[size++]=item;++moves;
    }
};
using Adapter=std::back_insert_iterator<Counted>;
using Traits=std::iterator_traits<Adapter>;
static_assert(std::is_same<Traits::iterator_category,std::output_iterator_tag>::value);
static_assert(std::is_same<Traits::value_type,void>::value);
static_assert(std::is_same<Traits::difference_type,std::ptrdiff_t>::value);
static_assert(std::is_same<Traits::pointer,void>::value);
static_assert(std::is_same<Traits::reference,void>::value);
static_assert(std::is_same<Adapter::container_type,Counted>::value);

int main(){
    Counted counted{0,0,0,0,{0,0,0,0,0,0,0,0},false};
    Adapter out=std::back_inserter(counted);
    if(&*out!=&out||&++out!=&out)return 1;
    auto prior=out++;
    if(counted.attempts||counted.size)return 2;
    const int five=5;
    *prior=five;*out++=7;
    const int rest[]={11,13,17};
    auto result=std::copy(rest,rest+3,out);
    if(counted.attempts!=5||counted.copies!=4||counted.moves!=1||counted.size!=5)return 3;
    if(counted.values[0]!=5||counted.values[1]!=7||counted.values[2]!=11||counted.values[3]!=13||counted.values[4]!=17)return 4;
    counted.fail=true;
    bool refused=false;
    try{*result++=19;}catch(const std::length_error&){refused=true;}
    if(!refused||counted.attempts!=6||counted.size!=5||counted.copies!=4||counted.moves!=1||counted.values[4]!=17)return 5;
    counted.fail=false;
    *result=23;
    if(counted.attempts!=7||counted.size!=6||counted.copies!=4||counted.moves!=2||counted.values[5]!=23)return 6;

    const char bytes[]={'b','s','o','n','\0','x'};
    std::string text;
    auto byteOut=std::back_inserter(text);
    // Actual BSON-style terminating loop; a separate counted append
    // retains embedded NUL as a byte rather than a C-string sentinel.
    for(unsigned i=0;i<sizeof(bytes)&&bytes[i];++i)*byteOut++=bytes[i];
    if(text.size()!=4||text[0]!='b'||text[3]!='n')return 7;
    *byteOut++=bytes[4];*byteOut++=bytes[5];
    if(text.size()!=6||text[4]!='\0'||text[5]!='x')return 8;

    std::vector<unsigned> numbers;
    const unsigned input[]={2u,4u,6u,8u};
    auto tail=std::copy(input,input+4,std::back_inserter(numbers));
    *tail++=10u;
    if(numbers.size()!=5||numbers[0]!=2u||numbers[4]!=10u)return 9;
    std::vector<std::string> strings;
    auto stringOut=std::back_inserter(strings);
    const std::string copy("copy");
    std::string movable("owned move payload");
    const char* original=movable.data();
    *stringOut++=copy;
    *stringOut++=std::move(movable);
    if(strings.size()!=2||strings[0]!="copy"||strings[1]!="owned move payload")return 10;
    if(strings[1].data()!=original||copy!="copy")return 11;
    movable="reused";
    if(strings[1]!="owned move payload"||movable!="reused")return 12;

    std::vector<bool> packed;
    auto bitOut=std::back_inserter(packed);
    for(unsigned i=0;i<17;++i)*bitOut++=(i%2==0);
    if(packed.size()!=17)return 13;
    for(unsigned i=0;i<17;++i)if(packed[i]!=(i%2==0))return 14;
    return 42;
}
