// SPDX-License-Identifier: Apache-2.0
#include <string>
#include <utility>
static_assert(noexcept(std::declval<const std::string&>().starts_with(':')));
struct Case { const char* data; std::size_t size; bool expected; };
int main(){
    std::string owned;const std::string& owner=owned;
    if(owner.starts_with(':')||owner.starts_with(char()))return 1;
    owned.reserve(16);const auto* fixed=owner.data();const auto cap=owner.capacity();
    unsigned matches=0,mismatches=0,colons=0;
    for(unsigned i=0;i<256;++i){
        const char byte=static_cast<char>(static_cast<unsigned char>(i));
        const char other=static_cast<char>(static_cast<unsigned char>(i+1));
        const char pattern[]={byte,':',char()};
        owned.assign(pattern,3);
        if(!owner.starts_with(byte)||owner.starts_with(other))return 2;
        ++matches;++mismatches;
        const bool colon=owner.starts_with(':');
        if(colon!=(i==static_cast<unsigned char>(':')))return 3;
        if(colon)++colons;
        if(owner.data()!=fixed||owner.capacity()!=cap||owner.size()!=3||
           static_cast<unsigned char>(owner[0])!=i||owner[1]!=':'||owner[2]!=char())return 4;
    }
    const char nul_prefix[]={':',char(),'x'};
    const char nul_first[]={char(),':','x'};
    const Case cases[]={
        {":core",5,true},{"Foo:core",8,false},{"core",4,false},
        {":",1,true},{"",0,false},{nul_prefix,3,true},{nul_first,3,false}
    };
    unsigned relative=0,not_relative=0;
    for(const auto& c:cases){
        owned.assign(c.data,c.size);
        if(owner.starts_with(':')!=c.expected||owner.data()!=fixed||
           owner.capacity()!=cap||owner.size()!=c.size)return 5;
        if(c.expected)++relative;else ++not_relative;
    }
    owned.clear();
    if(owner.starts_with(':')||owner.starts_with(char())||owner.data()!=fixed||owner.capacity()!=cap)return 6;
    if(matches!=256||mismatches!=256||colons!=1||relative!=3||not_relative!=4)return 7;
    return 42;
}
