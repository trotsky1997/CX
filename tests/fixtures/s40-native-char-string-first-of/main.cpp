// SPDX-License-Identifier: Apache-2.0
#include <string>
#include <type_traits>
#include <utility>
static_assert(noexcept(std::declval<const std::string&>().find_first_of(char(),0)));
static_assert(std::is_same<decltype(std::declval<const std::string&>().find_first_of(char())),std::string::size_type>::value);
int main(){
    char bytes[512];
    for(unsigned i=0;i<256;++i){
        bytes[i]=static_cast<char>(i);
        bytes[256+i]=static_cast<char>(i);
    }
    const std::string owner(bytes,sizeof(bytes)),path("/~0/a~1//tail/"),empty;
    const char* ptr=owner.data();const char* pptr=path.data();
    const auto cap=owner.capacity(),pcap=path.capacity();
    if(owner.size()!=512||path.size()!=14||!empty.empty())return 1;
    unsigned queries=0;
    for(unsigned i=0;i<256;++i){
        const char ch=static_cast<char>(i);
        if(owner.find_first_of(ch)!=i||owner.find_first_of(ch,i)!=i||
           owner.find_first_of(ch,i+1)!=i+256||
           owner.find_first_of(ch,i+256)!=i+256||
           owner.find_first_of(ch,i+257)!=std::string::npos||
           owner.find_first_of(ch,owner.size())!=std::string::npos||
           owner.find_first_of(ch,owner.size()+1)!=std::string::npos||
           owner.find_first_of(ch,std::string::npos)!=std::string::npos||
           empty.find_first_of(ch)!=std::string::npos)return 2;
        queries+=9;
    }
    // Actual found slash sequence and npos->0 termination shape used by
    // json_pointer::split. This is a search witness, not a JSON parser.
    const std::size_t slash_expected[]={3,7,8,13};
    unsigned slashes=0;
    for(std::size_t slash=path.find_first_of('/',1),start=1;
        start!=0;start=(slash==std::string::npos)?0:slash+1,
        slash=path.find_first_of('/',start)){
        if(slash==std::string::npos){if(slashes!=4)return 3;}
        else{if(slashes>=4||slash!=slash_expected[slashes])return 4;++slashes;}
    }
    const std::size_t tilde_expected[]={1,5};unsigned tildes=0;
    for(std::size_t pos=path.find_first_of('~');pos!=std::string::npos;
        pos=path.find_first_of('~',pos+1)){
        if(tildes>=2||pos!=tilde_expected[tildes])return 5;++tildes;
    }
    // New overload affects these existing actual overload candidates.
    const char set[]={char(),static_cast<char>(0x80)};
    if(owner.find_first_of(set,1,2)!=128||
       owner.find_first_of("/~")!=47||owner.find_first_of(path)!=47)return 6;
    if(queries!=2304||slashes!=4||tildes!=2||owner.data()!=ptr||path.data()!=pptr||
       owner.capacity()!=cap||path.capacity()!=pcap||owner.size()!=512||path.size()!=14)return 7;
    for(unsigned i=0;i<512;++i)if(owner[i]!=bytes[i])return 8;
    const char expected[]="/~0/a~1//tail/";
    for(unsigned i=0;i<14;++i)if(path[i]!=expected[i])return 9;
    return 42;
}
