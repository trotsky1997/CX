// SPDX-License-Identifier: Apache-2.0
#include <cx/json_linux_path.hpp>
#include <type_traits>
using cx::detail::json_linux_path::path_from_bytes;
using cx::detail::json_linux_path::path_bytes;
static_assert(std::is_same<std::filesystem::path::value_type,char>::value);
static_assert(std::is_same<decltype(path_bytes(std::declval<const std::filesystem::path&>())),const std::string&>::value);
int main(){
    char source[7]={'a','/','/','b','/',static_cast<char>(0xc3),static_cast<char>(0xa9)};
    auto p=path_from_bytes(source,7);
    const auto& bytes=path_bytes(p);
    if(&bytes!=&p.native()||bytes.data()==source||bytes.size()!=7||
       bytes[0]!='a'||bytes[1]!='/'||bytes[2]!='/'||bytes[3]!='b'||
       bytes[4]!='/'||static_cast<unsigned char>(bytes[5])!=0xc3||
       static_cast<unsigned char>(bytes[6])!=0xa9)return 1;
    source[0]='z';if(path_bytes(p)[0]!='a')return 2;
    const char nul[3]={'a','\0','b'};
    auto np=path_from_bytes(nul,3);
    if(path_bytes(np).size()!=3||path_bytes(np)[0]!='a'||path_bytes(np)[1]!=0||path_bytes(np)[2]!='b')return 3;
    const char high[2]={'x',static_cast<char>(0xff)};
    auto hp=path_from_bytes(high,2);
    if(path_bytes(hp).size()!=2||path_bytes(hp)[0]!='x'||static_cast<unsigned char>(path_bytes(hp)[1])!=255)return 4;
    auto empty=path_from_bytes(nullptr,0);
    if(!path_bytes(empty).empty())return 5;
    // A second owned path has separate storage even where its bytes agree.
    auto clone=path_from_bytes(path_bytes(p).data(),path_bytes(p).size());
    if(path_bytes(clone)!=path_bytes(p)||path_bytes(clone).data()==path_bytes(p).data())return 6;
    return 42;
}
