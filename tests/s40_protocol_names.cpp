// SPDX-License-Identifier: Apache-2.0
#include "../src/cli_protocol_names.hpp"
#include <cstring>
using cx::cli::manual_protocol_name;
static_assert(manual_protocol_name("serve",5)&&manual_protocol_name("mcp",3));
static_assert(manual_protocol_name("dap",3)&&manual_protocol_name("lsp",3));
static_assert(manual_protocol_name("repl",4)&&manual_protocol_name("debug",5));
static_assert(manual_protocol_name("protocol",8));
static_assert(!manual_protocol_name("Serve",5)&&!manual_protocol_name("serveX",6));
static_assert(!manual_protocol_name("m\0p",3)&&!manual_protocol_name(nullptr,3));
int main(int argc,char** argv){
    if(argc!=15)return 1;
    for(int i=1;i<argc;++i)
        if(manual_protocol_name(argv[i],std::strlen(argv[i]))!=(i<=7))return 2;
    const char embedded[]={'m','\0','p'};
    return !manual_protocol_name(embedded,3)&&!manual_protocol_name(nullptr,0)?42:3;
}
