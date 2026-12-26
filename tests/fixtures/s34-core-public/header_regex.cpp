#include <cx/core/byte_buffer.hpp>
#include <cx/core/scalar_regex.hpp>

extern "C" int header_regex() noexcept {
    cx::ByteBuffer pattern,input;
    if (!pattern.try_append(97) || !pattern.try_append(43) || !pattern.try_append(98)) return -1;
    for(int i=0;i<31;++i) if(!input.try_append(97))return -2;
    if(!input.try_append(98))return -3;
    cx::ScalarRegex regex;
    cx::RegexCompileResult compiled{};
    cx::RegexMatchResult match{};
    if(regex.compile(pattern,compiled)!=cx::RegexCompileStatus::ok ||
       regex.full_match(input,match)!=cx::RegexMatchStatus::matched ||
       match.begin!=0 || match.end!=32 || match.input_bytes!=32) return -4;
    return 12;
}
