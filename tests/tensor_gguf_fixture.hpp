// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "tensor_test.hpp"
#include <bit>
#include <string_view>
#include <vector>
namespace tensor_test {
struct GgufFixture {
    std::vector<std::byte> bytes;
    void word(std::uint64_t value,unsigned width){for(unsigned i=0;i<width;++i)bytes.push_back(static_cast<std::byte>((value>>(i*8))&255));}
    void text(std::string_view value){word(value.size(),8);for(unsigned char c:value)bytes.push_back(static_cast<std::byte>(c));}
    void header(std::uint64_t tensors,std::uint64_t metadata){for(char c:std::string_view("GGUF"))bytes.push_back(static_cast<std::byte>(c));word(3,4);word(tensors,8);word(metadata,8);}
    void alignment(std::uint32_t value){text("general.alignment");word(4,4);word(value,4);}
    void directory(std::string_view name,std::uint32_t type,std::initializer_list<std::uint64_t> dimensions){text(name);word(dimensions.size(),4);for(auto dimension:dimensions)word(dimension,8);word(type,4);word(0,8);}
    void pad(std::size_t alignment){while(bytes.size()%alignment)bytes.push_back(std::byte{});}
};
}
