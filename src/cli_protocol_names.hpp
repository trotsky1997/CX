// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstddef>

namespace cx::cli {
namespace protocol_detail {
template<std::size_t N>
constexpr bool match(const char* bytes,std::size_t size,const char (&name)[N]) noexcept {
    if(size!=N-1||!bytes)return false;
    for(std::size_t i=0;i<size;++i)if(bytes[i]!=name[i])return false;
    return true;
}
}
// Fixed route classification, no allocated set, comparator, startup
// construction or mutable ownership. The caller supplies counted bytes.
constexpr bool manual_protocol_name(const char* bytes,std::size_t size) noexcept {
    using protocol_detail::match;
    switch(size){
    case 3:return match(bytes,size,"mcp")||match(bytes,size,"dap")||match(bytes,size,"lsp");
    case 4:return match(bytes,size,"repl");
    case 5:return match(bytes,size,"serve")||match(bytes,size,"debug");
    case 8:return match(bytes,size,"protocol");
    default:return false;
    }
}
}
