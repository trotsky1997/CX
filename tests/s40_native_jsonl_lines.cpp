// SPDX-License-Identifier: Apache-2.0
#include "../src/native_jsonl_lines.hpp"
#include <string>
#if !__STDC_HOSTED__
#include <cx/native_output.hpp>
#endif
using Cursor=cx::detail::NativeJsonlLines;
using Step=Cursor::Step;
int main(){
    constexpr char raw[]="{}\r\n{\"x\":\"\\u0000\"}\n";
    const std::string_view input(raw,sizeof(raw)-1);
    Cursor small(input);std::string_view row("untouched");
    if(!small.valid()||small.next(row)!=Step::row||row.data()!=raw||row.size()!=3||row[2]!='\r')return 1;
    if(small.next(row)!=Step::row||row.data()!=raw+4||row.size()!=14)return 2;
    const auto old=row;
    if(small.next(row)!=Step::done||row.data()!=old.data()||row.size()!=old.size()||
       small.rows()!=2||small.bytes_examined()!=input.size())return 3;
    Cursor empty{std::string_view()};if(empty.valid()||empty.next(row)!=Step::invalid||
       empty.bytes_examined()!=0||row.data()!=old.data())return 4;
    Cursor unterminated(std::string_view("{}"));if(unterminated.valid()||unterminated.next(row)!=Step::invalid||
       unterminated.bytes_examined()!=1)return 5;
    Cursor blank(std::string_view("{}\n\n"));if(blank.next(row)!=Step::row||blank.next(row)!=Step::invalid||
       blank.valid()||blank.rows()!=1||blank.next(row)!=Step::invalid)return 6;
    const char nul[]={'{','}',0,'\n'};
    Cursor raw_nul(std::string_view(nul,4));
    if(raw_nul.next(row)!=Step::invalid||raw_nul.rows()!=0||raw_nul.bytes_examined()!=4)return 7;
    std::string byte_limit(Cursor::byte_limit,'x');
    byte_limit[byte_limit.size()-1]='\n';
    Cursor at_byte_limit(std::string_view(byte_limit.data(),byte_limit.size()));
    if(at_byte_limit.next(row)!=Step::row||row.data()!=byte_limit.data()||row.size()!=Cursor::byte_limit-1||
       at_byte_limit.next(row)!=Step::done||at_byte_limit.bytes_examined()!=Cursor::byte_limit)return 8;
    std::string too_large(Cursor::byte_limit+1,'x');too_large[too_large.size()-1]='\n';
    Cursor beyond_bytes(std::string_view(too_large.data(),too_large.size()));
    if(beyond_bytes.next(row)!=Step::invalid||beyond_bytes.bytes_examined()!=0)return 9;
    std::string rows(Cursor::row_limit*3+3,'x');
    for(std::size_t i=0;i<rows.size();i+=3){rows[i]='{';rows[i+1]='}';rows[i+2]='\n';}
    Cursor at_rows(std::string_view(rows.data(),Cursor::row_limit*3));
    for(std::size_t i=0;i<Cursor::row_limit;++i){
        if(at_rows.next(row)!=Step::row||row.data()!=rows.data()+i*3||row.size()!=2)return 10;
    }
    if(at_rows.next(row)!=Step::done||at_rows.rows()!=Cursor::row_limit||
       at_rows.bytes_examined()!=Cursor::row_limit*3)return 11;
    Cursor beyond_rows(std::string_view(rows.data(),rows.size()));
    for(std::size_t i=0;i<Cursor::row_limit;++i)if(beyond_rows.next(row)!=Step::row)return 12;
    if(beyond_rows.next(row)!=Step::invalid||beyond_rows.rows()!=Cursor::row_limit||
       beyond_rows.bytes_examined()!=Cursor::row_limit*3+1)return 13;
#if !__STDC_HOSTED__
    auto& output=cx::native::standard_output();
    output.text("JSONL_WORK small_bytes=").unsigned_decimal(small.bytes_examined())
          .text(" max_bytes=").unsigned_decimal(at_byte_limit.bytes_examined())
          .text(" max_rows=").unsigned_decimal(at_rows.rows())
          .text(" row_bytes=").unsigned_decimal(at_rows.bytes_examined())
          .text(" overflow_examined=").unsigned_decimal(beyond_rows.bytes_examined())
          .character('\n').flush();
    if(!output.good())return 14;
#endif
    return 42;
}
