// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/model/capnp.hpp>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <utility>
#include <vector>
namespace unit {
inline void require(bool value, const char* expression) {
    if (!value) { std::fprintf(stderr, "Failed: %s\n", expression); std::abort(); }
}
inline void store(cx::MutableBytes bytes, std::size_t at, unsigned width, std::uint64_t value) {
    for (unsigned i=0; i<width; ++i) bytes[at+i]=std::byte((value>>(i*8))&255);
}
inline std::uint64_t load(cx::Bytes bytes, std::size_t at, unsigned width=8) {
    std::uint64_t result=0;
    for (unsigned i=0; i<width; ++i) result|=std::uint64_t(std::to_integer<unsigned char>(bytes[at+i]))<<(i*8);
    return result;
}
inline cx::Buffer frame(std::initializer_list<std::vector<std::uint64_t>> segments) {
    const auto count=segments.size(); const auto header=((count+2)&~std::size_t(1))*4;
    std::size_t size=header; for (const auto& segment:segments) size+=segment.size()*8;
    auto output=cx::Buffer::with_size(size); auto bytes=output.bytes();
    store(bytes,0,4,count-1); std::size_t id=0,at=header;
    for (const auto& segment:segments) {
        store(bytes,(++id)*4,4,segment.size());
        for (auto word:segment) { store(bytes,at,8,word); at+=8; }
    }
    return output;
}
}
#define CHECK(...) ::unit::require(static_cast<bool>((__VA_ARGS__)), #__VA_ARGS__)
