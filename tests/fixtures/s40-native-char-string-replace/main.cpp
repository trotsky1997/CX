// SPDX-License-Identifier: Apache-2.0
#include <string>
#include <type_traits>
#include <utility>
#include <cx/owned_char_storage.hpp>
static_assert(std::is_same<decltype(std::declval<std::string&>().replace(0,0,std::declval<const std::string&>())),std::string&>::value);
bool same_bytes(const std::string& value,const char* bytes,std::size_t count){
    if(value.size()!=count||value.data()[count]!='\0')return false;
    for(std::size_t i=0;i<count;++i)if(value[i]!=bytes[i])return false;
    return true;
}
unsigned replace_matches(std::string& s,const std::string& from,const std::string& to){
    unsigned count=0;
    // Actual dependent vendor search/replace iteration shape; independent
    // owner test, not a JSON parser or mock. Nonempty needle required.
    for(auto pos=s.find(from);pos!=std::string::npos;
        s.replace(pos,from.size(),to),pos=s.find(from,pos+to.size()))++count;
    return count;
}
int allocation_failure(){
    // Actual initial owner capacity8MiB, bounded task-local limit16MiB.
    // Self insertion requires one 16MiB growth request (plus metadata).
    constexpr std::size_t size=4ul*1024*1024+1;
    std::string retained(size,'a');
    retained[0]='p';retained[size/2]=char();retained[size-1]=static_cast<char>(0x80);
    const auto cap=retained.capacity();const char* original=retained.data();
    if(cap!=8ul*1024*1024)return 20;
    bool refused=false;
    try{retained.replace(size,0,retained);}
    catch(const std::bad_alloc&){refused=true;}
    if(!refused||retained.size()!=size||retained.capacity()!=cap||retained.data()!=original||
       retained.data()[size]!='\0')return 21;
    for(std::size_t i=0;i<size;++i){
        const char wanted=i==0?'p':i==size/2?char():i==size-1?static_cast<char>(0x80):'a';
        if(retained[i]!=wanted)return 22;
    }
    const std::string empty;
    retained.replace(1,1,empty);
    if(retained.size()!=size-1||retained[0]!='p'||retained[size/2-1]!=char()||
       retained[size-2]!=static_cast<char>(0x80)||retained.data()!=original)return 23;
    return 42;
}
int main(int argc,char**){
    if(argc==2)return allocation_failure();
    if(argc==3){std::string empty;const std::string replacement;empty.replace(1,0,replacement);return 99;}
    std::string text("abcdef");text.reserve(64);
    const std::string replacement("XY"),empty;
    const char* original=text.data();const auto cap=text.capacity();
    if(&text.replace(2,2,replacement)!=&text||!same_bytes(text,"abXYef",6))return 1;
    if(!same_bytes(text.replace(2,2,empty),"abef",4))return 2;
    if(!same_bytes(text.replace(2,0,replacement),"abXYef",6))return 3;
    if(!same_bytes(text.replace(4,std::string::npos,replacement),"abXYXY",6))return 4;
    if(!same_bytes(text.replace(text.size(),0,empty),"abXYXY",6)||
       !same_bytes(text.replace(0,std::string::npos,text),"abXYXY",6))return 5;
    if(!same_bytes(text.replace(1,2,text),"aabXYXYYXY",10))return 6;
    if(!same_bytes(text.replace(0,std::string::npos,empty),"",0))return 7;
    const char raw[]={char(),static_cast<char>(0x80),'/'};
    const std::string binary(raw,sizeof(raw));
    if(!same_bytes(text.replace(0,0,binary),raw,3))return 8;
    const char result[]={char(),char(),static_cast<char>(0x80),'/','/'};
    if(!same_bytes(text.replace(1,1,binary),result,5)||text.data()!=original||text.capacity()!=cap)return 9;

    std::string grown("0123456789abcdef");
    const auto oldcap=grown.capacity();
    if(!same_bytes(grown.replace(8,1,grown),"012345670123456789abcdef9abcdef",31)||oldcap!=16||grown.capacity()!=32)return 10;
    grown.replace(grown.size(),0,text);
    if(grown.size()!=36||grown.capacity()!=64||text.data()!=original||text.capacity()!=cap||
       grown.data()[36]!='\0')return 11;
    for(unsigned i=0;i<31;++i)if(grown[i]!="012345670123456789abcdef9abcdef"[i])return 12;
    for(unsigned i=0;i<5;++i)if(grown[31+i]!=result[i])return 13;

    std::string token("/~a/b~");
    const std::string tilde("~"),escaped_tilde("~0"),slash("/"),escaped_slash("~1");
    const char* token_data=token.data();const auto token_cap=token.capacity();
    if(replace_matches(token,tilde,escaped_tilde)!=2||
       replace_matches(token,slash,escaped_slash)!=2||!same_bytes(token,"~1~0a~1b~0",10))return 14;
    if(replace_matches(token,escaped_slash,slash)!=2||
       replace_matches(token,escaped_tilde,tilde)!=2||!same_bytes(token,"/~a/b~",6)||
       token.data()!=token_data||token.capacity()!=token_cap)return 15;

    cx::rt::owned_char_storage limited(8),oversized(16);
    if(!limited.try_assign("abc",3)||!oversized.try_assign("123456789",9))return 16;
    const char* low=limited.data();
    if(limited.try_replace_from(1,0,oversized)||limited.try_replace_from(4,0,limited)||
       limited.data()!=low||limited.size()!=3||limited.capacity()!=8||
       low[0]!='a'||low[1]!='b'||low[2]!='c'||low[3]!='\0')return 17;
    if(!limited.try_replace_from(1,1,limited)||limited.size()!=5||limited.data()!=low||
       low[0]!='a'||low[1]!='a'||low[2]!='b'||low[3]!='c'||low[4]!='c'||low[5]!='\0')return 18;
    std::string fresh;
    if(!same_bytes(fresh.replace(0,0,replacement),"XY",2))return 19;
    return 42;
}
