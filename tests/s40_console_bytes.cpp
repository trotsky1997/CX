// SPDX-License-Identifier: Apache-2.0
#include "../src/console_bytes.hpp"
#include <cstdio>
#if !__STDC_HOSTED__
#include <cx/native_output.hpp>
#endif
int main(){
    const std::string bytes("a\0b",3);
    if(!cx::console::out("version:",bytes,'\n',std::string_view("\xc3\xa9",2)))return 1;
    if(!cx::console::err("error:",std::string_view("x\0y",3),'\n'))return 2;
    FILE* file=std::fopen("owned.bin","wb");
    if(!file)return 3;
    {
#if __STDC_HOSTED__
        cx::console::Writer writer(file);
#else
        cx::native::OutputStream actual(file);cx::console::Writer writer(actual);
#endif
        if(!cx::console::emit(writer,"file:",bytes,'!')||!writer.good())return 4;
    }
    if(std::fclose(file)!=0)return 5;
    file=std::fopen("read-only.bin","rb");if(!file)return 6;
    {
#if __STDC_HOSTED__
        cx::console::Writer writer(file);
#else
        cx::native::OutputStream actual(file);cx::console::Writer writer(actual);
#endif
        if(cx::console::emit(writer,"no",bytes)||writer.good()||
           writer.write("late",4)||writer.flush())return 7;
    }
    // A failed attempted write may leave the FILE error indicator set;
    // fclose must still release the real borrowed handle.
    (void)std::fclose(file);
    file=std::fopen("invalid.bin","wb");if(!file)return 8;
    {
#if __STDC_HOSTED__
        cx::console::Writer writer(file);
#else
        cx::native::OutputStream actual(file);cx::console::Writer writer(actual);
#endif
        if(!writer.write(nullptr,0)||writer.write(nullptr,1)||
           writer.good()||writer.write("late",4)||writer.flush())return 9;
    }
    if(std::fclose(file)!=0)return 10;
    return 42;
}
