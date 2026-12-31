// SPDX-License-Identifier: Apache-2.0
#include "../support/cx/json_bytes.hpp"
#include <cx/native_output.hpp>
int main(){
    std::string bytes("prior");cx::JsonBytesWork work;
    FILE* file=::fopen("payload.bin","rb");if(!file)return 1;
    if(cx::read_json_bytes(file,8,bytes,work)!=cx::JsonBytesStatus::ok||bytes.size()!=8||bytes[1]!='\0'||bytes[7]!='\n'||work.bytes!=8||work.read_calls!=1||::fclose(file)!=0)return 2;
    file=::fopen("payload.bin","rb");if(!file)return 3;
    if(cx::read_json_bytes(file,7,bytes,work)!=cx::JsonBytesStatus::too_large||work.bytes!=8||work.read_calls!=1||bytes.size()!=8||::fclose(file)!=0)return 4;
    file=::fopen("empty.bin","wb");if(!file)return 5;
    if(cx::read_json_bytes(file,8,bytes,work)!=cx::JsonBytesStatus::read_error||bytes.size()!=8||::fclose(file)!=0)return 6;
    file=::fopen("empty.bin","rb");if(!file)return 7;
    if(cx::read_json_bytes(file,0,bytes,work)!=cx::JsonBytesStatus::ok||!bytes.empty()||work.bytes!=0||work.read_calls!=1||::fclose(file)!=0)return 8;
    if(cx::read_json_bytes(nullptr,8,bytes,work)!=cx::JsonBytesStatus::invalid_input)return 9;
    auto& out=cx::native::standard_output();out.text("JSON_BYTES_NATIVE_PASS exact=8 probe=1 rollback=2 empty=1\n").flush();
    return out.good()?42:10;
}
