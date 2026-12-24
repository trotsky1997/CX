#include <cx/http/hpack_huffman.hpp>
#include <cassert>
#include <string>
using namespace cx::http::hpack;
int main() {
    std::string all;
    for(unsigned i=0;i<256;++i)all.push_back(static_cast<char>(i));
    auto bytes=huffman_encode(all,4096);assert(bytes);
    auto text=huffman_decode(*bytes,256);assert(text&&*text==all);
    auto shorter=huffman_encode("www.example.com",64);assert(shorter);
    auto roundtrip=huffman_decode(*shorter,64);assert(roundtrip&&*roundtrip=="www.example.com");
    assert(!huffman_decode(*shorter,3));
    const Block invalid{0xff,0xff,0xff,0xff};assert(!huffman_decode(invalid,64));
    auto empty=huffman_encode("",0);assert(empty&&empty->empty());
}
