// SPDX-License-Identifier: Apache-2.0
#include <cx/core/scalar_csv.hpp>
bool scalar_csv_same(const cx::ByteBuffer& a,const cx::ByteBuffer& b){
    if(a.size()!=b.size())return false;
    for(int i=0;i<a.size();++i){
        unsigned int x=0u,y=0u;
        if(!a.try_read(i,x)||!b.try_read(i,y)||x!=y)return false;
    }
    return true;
}
int scalar_csv_unit(){
    cx::ScalarCsvRecord record;
    cx::ScalarCsvWork work;
    cx::ByteBuffer in;cx::ByteBuffer out;
    unsigned int byte=99u;
    int length=-1;bool quoted=true;
    if(!out.try_append(90u))return 1;
    if(record.encode(out,true,work)!=cx::ScalarCsvStatus::invalid_record||out.size()!=1)return 2;
    if(record.field_count()!=0||record.payload_size()!=0||record.field_capacity()!=8||record.payload_capacity()!=64)return 3;
    // A,"b,c","x""y" CRLF -- actual ASCII bytes, no string/pointer source.
    if(!in.try_append(65u)||!in.try_append(44u)||!in.try_append(34u)||!in.try_append(98u)||
       !in.try_append(44u)||!in.try_append(99u)||!in.try_append(34u)||!in.try_append(44u)||
       !in.try_append(34u)||!in.try_append(120u)||!in.try_append(34u)||!in.try_append(34u)||
       !in.try_append(121u)||!in.try_append(34u)||!in.try_append(13u)||!in.try_append(10u))return 4;
    if(record.decode(in,work)!=cx::ScalarCsvStatus::ok||record.field_count()!=3||record.payload_size()!=7||
       work.bytes_read!=16||work.bytes_written!=7||work.fields!=3||work.quote_bytes!=6||
       work.quoted_fields!=2||work.escaped_quotes!=1||work.record_terminators!=1||work.error_offset!=-1)return 5;
    if(!record.field_info(0,length,quoted)||length!=1||quoted||
       !record.field_info(1,length,quoted)||length!=3||!quoted||
       !record.field_info(2,length,quoted)||length!=3||!quoted)return 6;
    if(!record.try_byte(1,1,byte)||byte!=44u||!record.try_byte(2,1,byte)||byte!=34u||
       record.try_byte(2,3,byte)||byte!=34u||
       record.field_info(3,length,quoted)||length!=3||!quoted)return 7;
    if(record.encode(out,true,work)!=cx::ScalarCsvStatus::ok||!scalar_csv_same(in,out)||
       work.bytes_read!=7||work.bytes_written!=16||work.quote_bytes!=6||work.escaped_quotes!=1)return 8;
    cx::ByteBuffer small;
    if(!small.try_set_capacity(4)||!small.try_append(77u)||
       record.encode(small,true,work)!=cx::ScalarCsvStatus::capacity||work.error_offset!=4||
       small.size()!=1||!small.try_read(0,byte)||byte!=77u)return 9;
    cx::ByteBuffer malformed;
    if(!malformed.try_append(97u)||!malformed.try_append(34u)||
       record.decode(malformed,work)!=cx::ScalarCsvStatus::unexpected_quote||work.error_offset!=1||
       record.field_count()!=3||!record.try_byte(2,1,byte)||byte!=34u)return 10;
    malformed.clear();
    if(!malformed.try_append(34u)||record.decode(malformed,work)!=cx::ScalarCsvStatus::truncated_quote||
       work.error_offset!=1||record.field_count()!=3)return 11;
    malformed.clear();
    if(!malformed.try_append(97u)||!malformed.try_append(13u)||
       record.decode(malformed,work)!=cx::ScalarCsvStatus::truncated_crlf||work.error_offset!=2)return 12;
    if(!malformed.try_append(10u)||!malformed.try_append(98u)||
       record.decode(malformed,work)!=cx::ScalarCsvStatus::trailing_record||work.error_offset!=3)return 13;
    malformed.clear();
    for(int i=0;i<7;++i)if(!malformed.try_append(44u))return 14;
    if(record.decode(malformed,work)!=cx::ScalarCsvStatus::ok||record.field_count()!=8)return 15;
    if(!malformed.try_append(44u)||record.decode(malformed,work)!=cx::ScalarCsvStatus::capacity||
       work.error_offset!=8||record.field_count()!=8)return 16;
    malformed.clear();
    for(int i=0;i<64;++i)if(!malformed.try_append(88u))return 17;
    if(record.decode(malformed,work)!=cx::ScalarCsvStatus::ok||record.payload_size()!=64||
       record.encode(out,false,work)!=cx::ScalarCsvStatus::ok||out.size()!=64)return 18;
    if(record.encode(out,true,work)!=cx::ScalarCsvStatus::capacity||work.error_offset!=64||
       out.size()!=64||!out.try_read(63,byte)||byte!=88u)return 19;
    malformed.clear();
    if(!malformed.try_append(0u)||record.decode(malformed,work)!=cx::ScalarCsvStatus::invalid_character||
       work.error_offset!=0||record.payload_size()!=64)return 20;
    malformed.clear();
    if(!malformed.try_append(44u)||record.decode(malformed,work)!=cx::ScalarCsvStatus::ok||
       record.field_count()!=2||record.payload_size()!=0)return 21;
    malformed.clear();
    if(record.decode(malformed,work)!=cx::ScalarCsvStatus::ok||
       record.field_count()!=1||record.payload_size()!=0||
       record.encode(out,false,work)!=cx::ScalarCsvStatus::ok||out.size()!=0)return 22;
    return 0;
}

