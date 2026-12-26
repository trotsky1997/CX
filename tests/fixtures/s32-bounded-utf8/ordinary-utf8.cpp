#include <cx/core/bounded_utf8.hpp>
using cx::ByteBuffer;
using cx::Utf8Error;
bool bad(unsigned int a,unsigned int b,unsigned int c,unsigned int d,int n,
         Utf8Error error,unsigned int offset,unsigned int examined) {
    ByteBuffer bytes;
    if(n>0&&!bytes.try_append(a))return false;
    if(n>1&&!bytes.try_append(b))return false;
    if(n>2&&!bytes.try_append(c))return false;
    if(n>3&&!bytes.try_append(d))return false;
    auto validation=cx::validate_utf8(bytes);
    auto decode=cx::decode_utf8(bytes,0u);
    return validation.error==error&&validation.error_offset==offset&&validation.examined==examined&&
           validation.scalars==0u&&decode.error==error&&decode.consumed==0u&&
           decode.error_offset==offset&&decode.examined==examined;
}
int main(){
    ByteBuffer bytes;
    if(!cx::append_utf8_scalar(bytes,0u)||!cx::append_utf8_scalar(bytes,0x7fu)||
       !cx::append_utf8_scalar(bytes,0x80u)||!cx::append_utf8_scalar(bytes,0x7ffu)||
       !cx::append_utf8_scalar(bytes,0x800u)||!cx::append_utf8_scalar(bytes,0xd7ffu)||
       !cx::append_utf8_scalar(bytes,0xe000u)||!cx::append_utf8_scalar(bytes,0xffffu)||
       !cx::append_utf8_scalar(bytes,0x10000u)||!cx::append_utf8_scalar(bytes,0x10ffffu))return 1;
    auto valid=cx::validate_utf8(bytes);
    if(!valid.valid()||valid.scalars!=10u||valid.examined!=26u||valid.error_offset!=26u||bytes.size()!=26)return 2;
    auto nul=cx::decode_utf8(bytes,0u);
    auto min2=cx::decode_utf8(bytes,2u);
    auto max4=cx::decode_utf8(bytes,22u);
    if(!nul.valid()||nul.scalar!=0u||min2.scalar!=0x80u||min2.consumed!=2u||
       max4.scalar!=0x10ffffu||max4.consumed!=4u||max4.examined!=4u)return 3;
    unsigned int byte=0;
    if(!bytes.try_read(22,byte)||byte!=0xf4u||!bytes.try_read(23,byte)||byte!=0x8fu||
       !bytes.try_read(24,byte)||byte!=0xbfu||!bytes.try_read(25,byte)||byte!=0xbfu)return 4;
    if(!bad(0xc0,0x80,0,0,2,Utf8Error::overlong,0,1)||
       !bad(0xe0,0x9f,0x80,0,3,Utf8Error::overlong,1,2)||
       !bad(0xed,0xa0,0x80,0,3,Utf8Error::surrogate,1,2)||
       !bad(0xf0,0x8f,0xbf,0xbf,4,Utf8Error::overlong,1,2)||
       !bad(0xf4,0x90,0x80,0x80,4,Utf8Error::out_of_range,1,2))return 5;
    if(!bad(0xf5,0x80,0x80,0x80,4,Utf8Error::out_of_range,0,1)||
       !bad(0xff,0,0,0,1,Utf8Error::invalid_lead,0,1)||
       !bad(0x80,0,0,0,1,Utf8Error::invalid_lead,0,1)||
       !bad(0xe1,0x80,0x41,0,3,Utf8Error::invalid_continuation,2,3)||
       !bad(0xf1,0x80,0x80,0,3,Utf8Error::truncated,3,3))return 6;
    if(cx::append_utf8_scalar(bytes,0xd800u)||cx::append_utf8_scalar(bytes,0x110000u)||bytes.size()!=26)return 7;
    ByteBuffer limited;
    if(!limited.try_set_capacity(3)||!limited.try_append(42u)||cx::append_utf8_scalar(limited,0x10000u)||
       limited.size()!=1||!limited.try_read(0,byte)||byte!=42u)return 8;
    cx::Utf8Text text;
    ByteBuffer malformed;
    if(!malformed.try_append(0xedu)||!malformed.try_append(0xa0u)||
       text.try_append_utf8(malformed)||!text.empty()||!text.try_append_utf8(bytes))return 9;
    if(text.byte_size()!=26||text.try_append_scalar(0xdfffu)||!text.try_append_scalar(42u)||
       text.validate().scalars!=11u||text.validate().examined!=27u)return 10;
    auto continuation=text.decode_at(3u);auto answer=text.decode_at(26u);
    if(continuation.error!=Utf8Error::invalid_lead||!answer.valid()||answer.scalar!=42u)return 11;
    if(text.try_replace_utf8(malformed)||text.byte_size()!=27||
       !text.try_replace_utf8(limited)||text.byte_size()!=1||text.decode_at(0u).scalar!=42u)return 14;
    ByteBuffer prefix;
    if(!prefix.try_append(0x41u)||!prefix.try_append(0xe1u)||!prefix.try_append(0x80u))return 12;
    auto truncated=cx::validate_utf8(prefix);
    if(truncated.error!=Utf8Error::truncated||truncated.scalars!=1u||truncated.examined!=3u||
       truncated.error_offset!=3u||cx::decode_utf8(prefix,4u).error!=Utf8Error::invalid_offset)return 13;
    return static_cast<int>(answer.scalar);
}
