// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cpu_detail.hpp"
#include <string_view>
namespace cx::tensor::gguf_detail {
inline bool utf8(std::string_view text){for(std::size_t i=0;i<text.size();){auto first=static_cast<unsigned char>(text[i++]);if(first<128)continue;unsigned count;std::uint32_t cp,min;
    if(first>=0xc2&&first<=0xdf){count=1;cp=first&31;min=128;}else if(first>=0xe0&&first<=0xef){count=2;cp=first&15;min=2048;}else if(first>=0xf0&&first<=0xf4){count=3;cp=first&7;min=65536;}else return false;
    if(count>text.size()-i)return false;for(unsigned j=0;j<count;++j){auto byte=static_cast<unsigned char>(text[i++]);if((byte&192)!=128)return false;cp=(cp<<6)|(byte&63);}if(cp<min||cp>0x10ffff||(cp>=0xd800&&cp<=0xdfff))return false;}return true;}
inline bool key(std::string_view name){if(name.empty()||name.size()>65535)return false;bool segment=false;for(char c:name){if(c=='.'){if(!segment)return false;segment=false;}else{if(!((c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='_'))return false;segment=true;}}return segment;}
inline bool tensor_name(std::string_view name){return !name.empty()&&name.size()<=64&&name.find('\0')==std::string_view::npos&&utf8(name);}
inline bool architecture(std::string_view name){if(name.empty())return false;for(char c:name)if(!((c>='a'&&c<='z')||(c>='0'&&c<='9')))return false;return true;}
inline std::uint64_t load(cx::Bytes bytes,std::size_t offset,unsigned width){std::uint64_t result=0;for(unsigned i=0;i<width;++i)result|=static_cast<std::uint64_t>(std::to_integer<unsigned char>(bytes[offset+i]))<<(8*i);return result;}
struct Type {std::size_t values,bytes;};
inline Type type(std::uint32_t value){switch(value){case 0:return{1,4};case 1:case 25:case 30:return{1,2};case 24:return{1,1};case 26:return{1,4};case 27:case 28:return{1,8};case 2:return{32,18};case 3:return{32,20};case 6:return{32,22};case 7:return{32,24};case 8:return{32,34};case 9:return{32,36};default:return{0,0};}}
}
