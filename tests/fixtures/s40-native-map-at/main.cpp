// SPDX-License-Identifier: Apache-2.0
#include <map>
#include <string>
#include <stdexcept>
#include <type_traits>
#include <utility>
struct Payload {
    std::string owner;
    unsigned value;
    Payload(const char* bytes,unsigned n):owner(bytes),value(n){}
    Payload(const Payload&)=delete;
    Payload(Payload&&)=default;
    ~Payload() noexcept=default;
};
struct CountingLess {
    unsigned* work;
    bool operator()(const std::string& a,const std::string& b)const {
        ++*work;return a<b;
    }
};
using Map=std::map<std::string,Payload,CountingLess>;
static_assert(std::is_same<decltype(std::declval<Map&>().at(std::declval<const std::string&>())),Payload&>::value);
static_assert(std::is_same<decltype(std::declval<const Map&>().at(std::declval<const std::string&>())),const Payload&>::value);
static_assert(!noexcept(std::declval<Map&>().at(std::declval<const std::string&>())));
static bool what_is(const std::out_of_range& error){
    const char text[]="selected map key not found";
    const char* actual=error.what();
    for(unsigned i=0;i<sizeof(text);++i)if(actual[i]!=text[i])return false;
    return true;
}
static int hits(){
    unsigned comparisons=0;
    Map m(CountingLess{&comparisons});
    const char key_bytes[]={'k',char(),static_cast<char>(0x80),'x'};
    const std::string keys[]={std::string("a"),std::string(key_bytes,sizeof(key_bytes)),std::string("z")};
    for(unsigned i=0;i<3;++i){
        Payload value("owned",i+1);
        const char* owner=value.owner.data();
        auto entry=m.emplace(keys[i],std::move(value));
        if(!entry.second||entry.first->second.owner.data()!=owner||!value.owner.empty())return 1;
    }
    if(m.size()!=3)return 2;
    const Map& cm=m;
    unsigned checks=0;
    for(unsigned i=0;i<3;++i){
        comparisons=0;
        auto entry=m.find(keys[i]);
        const unsigned expected=comparisons;
        if(entry==m.end()||expected==0||expected>16)return 3;
        auto* identity=&entry->second;
        const char* owner=identity->owner.data();
        comparisons=0;
        Payload& mutable_value=m.at(keys[i]);
        if(comparisons!=expected||&mutable_value!=identity||
           mutable_value.owner.data()!=owner||mutable_value.value!=i+1)return 4;
        mutable_value.value+=10;
        comparisons=0;
        const Payload& const_value=cm.at(keys[i]);
        if(comparisons!=expected||&const_value!=identity||
           const_value.owner.data()!=owner||const_value.value!=i+11||m.size()!=3)return 5;
        if(i==1){
            if(entry->first.size()!=sizeof(key_bytes))return 6;
            for(unsigned j=0;j<sizeof(key_bytes);++j)if(entry->first[j]!=key_bytes[j])return 7;
        }
        checks+=2;
    }
    if(checks!=6)return 8;
    return 42;
}
static int misses(){
    unsigned comparisons=0;
    Map m(CountingLess{&comparisons}),empty(CountingLess{&comparisons});
    const std::string key("k"),missing("other");
    Payload value("owned",17);
    const char* owner=value.owner.data();
    const auto entry=m.emplace(key,std::move(value));
    if(!entry.second||m.size()!=1)return 9;
    auto* identity=&entry.first->second;
    const Map& cm=m;
    comparisons=0;const auto absent=m.find(missing);const unsigned expected=comparisons;
    if(absent!=m.end()||expected==0)return 10;
    unsigned caught=0;
    comparisons=0;
    try{(void)m.at(missing);return 11;}
    catch(const std::out_of_range& error){if(!what_is(error)||comparisons!=expected)return 12;++caught;}
    comparisons=0;
    try{(void)cm.at(missing);return 13;}
    catch(const std::out_of_range& error){if(!what_is(error)||comparisons!=expected)return 14;++caught;}
    comparisons=0;
    try{(void)empty.at(missing);return 15;}
    catch(const std::out_of_range& error){if(!what_is(error)||comparisons!=0)return 16;++caught;}
    if(caught!=3||m.size()!=1||!empty.empty()||m.find(missing)!=m.end()||
       &m.at(key)!=identity||identity->value!=17||identity->owner.data()!=owner)return 17;
    return 42;
}
int main(int argc,char** argv){
    if(argc!=2)return 18;
    if(argv[1][0]=='h'&&argv[1][1]==0)return hits();
    if(argv[1][0]=='m'&&argv[1][1]==0)return misses();
    return 19;
}
