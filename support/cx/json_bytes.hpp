// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstdio>
#include <string>
#include <cstddef>

namespace cx {
enum class JsonBytesStatus { ok, invalid_input, read_error, too_large, close_error, open_error };
struct JsonBytesWork { std::size_t bytes=0, read_calls=0; };

// Borrow an actual live FILE; consume at most limit+1 bytes, including
// one excess-byte probe. No partial destination publication on failure.
inline JsonBytesStatus read_json_bytes(FILE* input,std::size_t limit,std::string& output,JsonBytesWork& work) {
    work={};
    if(!input||limit>16u*1024u*1024u)return JsonBytesStatus::invalid_input;
    if(::ferror(input))return JsonBytesStatus::read_error;
    std::string staged;
    char buffer[4096];
    for(;;){
        const auto remaining=limit-staged.size();
        const auto request=remaining<sizeof(buffer)?remaining+1:sizeof(buffer);
        const auto got=::fread(buffer,1,request,input);
        ++work.read_calls;work.bytes+=got;
        if(::ferror(input))return JsonBytesStatus::read_error;
        if(got>remaining)return JsonBytesStatus::too_large;
        if(got)staged.append(buffer,got);
        if(got<request){
            if(!::feof(input))return JsonBytesStatus::read_error;
            output.swap(staged);return JsonBytesStatus::ok;
        }
    }
}
}
