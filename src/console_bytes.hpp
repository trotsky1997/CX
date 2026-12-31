// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <string>
#include <string_view>
#if __STDC_HOSTED__
#include <cstdio>
#else
#include <cx/native_output_api.hpp>
#endif

namespace cx::console {
// Explicit borrowed byte-output sink. No standard stream ABI, formatting
// or input. The caller owns any borrowed stream and its lifetime.
class Writer {
#if __STDC_HOSTED__
    std::FILE* stream_;
#else
    native::OutputStream* stream_;
#endif
    bool good_;
public:
#if __STDC_HOSTED__
    explicit Writer(std::FILE* stream)noexcept:stream_(stream),good_(stream&&!std::ferror(stream)){}
#else
    explicit Writer(native::OutputStream& stream)noexcept:stream_(&stream),good_(native::output_good(stream)){}
#endif
    Writer(const Writer&)=delete;
    Writer& operator=(const Writer&)=delete;
    bool good()const noexcept{return good_;}
    bool write(const char* bytes,std::size_t count)noexcept{
        if(!good_)return false;
        if(!bytes&&count){good_=false;return false;}
        if(!count)return true;
#if __STDC_HOSTED__
        good_=std::fwrite(bytes,1,count,stream_)==count&&!std::ferror(stream_);
#else
        good_=native::output_write(*stream_,bytes,count);
#endif
        return good_;
    }
    bool flush()noexcept{
        if(!good_)return false;
#if __STDC_HOSTED__
        good_=std::fflush(stream_)==0&&!std::ferror(stream_);
#else
        good_=native::output_flush(*stream_);
#endif
        return good_;
    }
};
inline bool part(Writer& w,const std::string& s)noexcept{return w.write(s.data(),s.size());}
inline bool part(Writer& w,std::string_view s)noexcept{return w.write(s.data(),s.size());}
inline bool part(Writer& w,char c)noexcept{return w.write(&c,1);}
inline bool part(Writer& w,const char* s)noexcept {
    if(!s)return w.write(nullptr,1);
    return w.write(s,std::char_traits<char>::length(s));
}
template<class... Parts> bool emit(Writer& w,const Parts&... parts)noexcept{
    return (part(w,parts)&&...)&&w.flush();
}
template<class... Parts> bool out(const Parts&... parts)noexcept{
#if __STDC_HOSTED__
    Writer writer(stdout);
#else
    Writer writer(native::standard_output());
#endif
    return emit(writer,parts...);
}
template<class... Parts> bool err(const Parts&... parts)noexcept{
#if __STDC_HOSTED__
    Writer writer(stderr);
#else
    Writer writer(native::standard_error());
#endif
    return emit(writer,parts...);
}
}
