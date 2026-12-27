// SPDX-License-Identifier: Apache-2.0
#include <algorithm>
#include <iterator>
#include <utility>
#include <type_traits>
#include <vector>
#include <string>
#include <stdexcept>
unsigned assignments=0,constructions=0;
struct MoveOnly {
    int value;
    explicit MoveOnly(int v=0) noexcept:value(v){}
    MoveOnly(const MoveOnly&)=delete;
    MoveOnly& operator=(const MoveOnly&)=delete;
    MoveOnly(MoveOnly&& other) noexcept:value(other.value){other.value=-1;++constructions;}
    MoveOnly& operator=(MoveOnly&& other) noexcept {
        value=other.value;other.value=-1;++assignments;return *this;
    }
};
struct ThrowingOut {
    using value_type=MoveOnly;
    unsigned attempts=0,size=0;
    MoveOnly items[3];
    void push_back(const MoveOnly&)=delete;
    void push_back(MoveOnly&& item) {
        ++attempts;
        if(attempts==2)throw std::length_error("range move stopped");
        items[size]=std::move(item);
        ++size;
    }
};
static_assert(std::is_same<decltype(std::move(static_cast<MoveOnly*>(nullptr),
    static_cast<MoveOnly*>(nullptr),static_cast<MoveOnly*>(nullptr))),MoveOnly*>::value);
static_assert(!__is_constructible(MoveOnly,const MoveOnly&));
int main(){
    MoveOnly input[]={MoveOnly(11),MoveOnly(13),MoveOnly(17)};
    MoveOnly output[3];
    assignments=0;constructions=0;
    auto* end=std::move(input,input+3,output);
    if(end!=output+3||assignments!=3||constructions!=0)return 1;
    if(output[0].value!=11||output[1].value!=13||output[2].value!=17||
       input[0].value!=-1||input[1].value!=-1||input[2].value!=-1)return 2;
    if(std::move(input,input,output+3)!=output+3||assignments!=3)return 3;

    // Same actual source vector / distinct destination append shape as
    // JSON destruction; independent live string owners, not a JSON mock.
    std::vector<std::string> from,to;
    from.reserve(3);to.reserve(4);
    from.push_back(std::string("first"));
    const char bytes[]={'p','a','y',char(),static_cast<char>(0x80)};
    from.push_back(std::string(bytes,sizeof(bytes)));
    from.push_back(std::string("third"));
    std::string spare("tail");
    const char* owned[]={from[0].data(),from[1].data(),from[2].data(),spare.data()};
    auto out=std::move(from.begin(),from.end(),std::back_inserter(to));
    if(from.size()!=3||to.size()!=3||to[0]!="first"||to[1].size()!=sizeof(bytes)||to[2]!="third")return 4;
    for(unsigned i=0;i<3;++i)if(to[i].data()!=owned[i]||!from[i].empty())return 5;
    for(unsigned i=0;i<sizeof(bytes);++i)if(to[1][i]!=bytes[i])return 6;
    // Returned adapter still targets live destination; the existing
    // one-argument move cast is an affected overload resolution path.
    *out=std::move(spare);
    if(to.size()!=4||to[3].data()!=owned[3]||to[3]!="tail"||!spare.empty())return 7;
    if(from.size()!=3||to[0].data()!=owned[0]||to[1].data()!=owned[1]||to[2].data()!=owned[2])return 8;

    MoveOnly pending[]={MoveOnly(23),MoveOnly(29),MoveOnly(31)};
    ThrowingOut stopped;
    const unsigned before=assignments;
    bool caught=false;
    try{(void)std::move(pending,pending+3,std::back_inserter(stopped));}
    catch(const std::length_error&){caught=true;}
    if(!caught||stopped.attempts!=2||stopped.size!=1||assignments!=before+1||
       stopped.items[0].value!=23||pending[0].value!=-1||
       pending[1].value!=29||pending[2].value!=31)return 9;
    return 42;
}
