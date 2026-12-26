// SPDX-License-Identifier: Apache-2.0
#include <cx/core/bounded_utf8.hpp>
#include <cassert>
#include <cstdio>
using cx::ByteBuffer;
using cx::Utf8Error;
int main(){
    unsigned int examined=0,rejected=0,valid=0;
    for(unsigned int lead=0;lead<=255;++lead){
        ByteBuffer input;assert(input.try_append(lead));
        auto result=cx::decode_utf8(input,0);
        assert(result.examined==1);++examined;
        if(lead<=0x7f){assert(result.valid()&&result.scalar==lead&&result.consumed==1);++valid;}
        else{
            assert(!result.valid()&&result.consumed==0);++rejected;
            if(lead==0xc0||lead==0xc1)assert(result.error==Utf8Error::overlong);
            else if(lead>=0xc2&&lead<=0xf4)assert(result.error==Utf8Error::truncated&&result.error_offset==1);
            else if(lead>=0xf5&&lead<=0xf7)assert(result.error==Utf8Error::out_of_range);
            else assert(result.error==Utf8Error::invalid_lead);
        }
    }
    const unsigned int scalars[]={0,0x7f,0x80,0x7ff,0x800,0xd7ff,0xe000,0xffff,0x10000,0x10ffff};
    const unsigned int widths[]={1,1,2,2,3,3,3,3,4,4};
    const unsigned int wire[]={0,0x7f,0xc2,0x80,0xdf,0xbf,0xe0,0xa0,0x80,0xed,0x9f,0xbf,0xee,0x80,0x80,0xef,0xbf,0xbf,0xf0,0x90,0x80,0x80,0xf4,0x8f,0xbf,0xbf};
    ByteBuffer buffer;
    for(unsigned int scalar:scalars)assert(cx::append_utf8_scalar(buffer,scalar));
    assert(buffer.size()==26);
    unsigned int byte=0;
    for(int i=0;i<26;++i)assert(buffer.try_read(i,byte)&&byte==wire[i]);
    unsigned int at=0;
    for(unsigned int i=0;i<10;++i){
        auto d=cx::decode_utf8(buffer,at);
        assert(d.valid()&&d.scalar==scalars[i]&&d.examined==widths[i]&&d.consumed==widths[i]);
        at+=d.consumed;
    }
    auto v=cx::validate_utf8(buffer);assert(v.valid()&&v.scalars==10&&v.examined==26&&v.error_offset==26);
    ByteBuffer full;assert(full.try_set_capacity(2)&&full.try_append(42));
    assert(!cx::append_utf8_scalar(full,0x80)&&full.size()==1&&full.try_read(0,byte)&&byte==42);
    assert(!cx::append_utf8_scalar(full,0xd800)&&!cx::append_utf8_scalar(full,0x110000));
    cx::Utf8Text text;assert(text.try_append_utf8(buffer));
    ByteBuffer bad;assert(bad.try_append(0x41)&&bad.try_append(0xed)&&bad.try_append(0xa0));
    v=cx::validate_utf8(bad);assert(v.error==Utf8Error::surrogate&&v.scalars==1&&v.examined==3&&v.error_offset==2);
    assert(!text.try_append_utf8(bad)&&text.byte_size()==26);
    assert(text.try_append_scalar(0)&&text.decode_at(26).scalar==0);
    assert(text.validate().examined==27);
    assert(!text.try_replace_utf8(bad)&&text.byte_size()==27);
    assert(text.try_replace_utf8(full)&&text.byte_size()==1&&text.decode_at(0).scalar==42);
    assert(examined==256&&valid==128&&rejected==128);
    std::printf("CORE_BOUNDED_UTF8_UNIT_PASS leads=%u valid=%u rejected=%u boundaryScalars=10 boundaryBytes=26\n",examined,valid,rejected);
}
