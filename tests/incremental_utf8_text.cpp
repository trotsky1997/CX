#include <cx/core/incremental_utf8_text.hpp>
#include <cassert>
int main(){
    cx::IncrementalUtf8Text stream;
    const std::array<std::byte,2> prefix{std::byte{0xf0},std::byte{0x9f}};
    const std::array<std::byte,2> suffix{std::byte{0x98},std::byte{0x80}};
    auto a=stream.feed(prefix);assert(a&&a->utf8().empty());
    auto b=stream.feed(suffix);assert(b&&b->utf8().size()==4);
    assert(stream.finish());
    cx::IncrementalUtf8Text bad;assert(bad.feed(prefix));
    auto error=bad.finish();assert(!error&&error.error().offset==0);
}
