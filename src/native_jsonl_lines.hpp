// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstddef>
#include <string_view>

namespace cx::detail {
// Private bounded Native safety-report row cursor. Caller owns the
// input bytes through synchronous row parse; no storage or copy of a
// receipt/row, no borrowed view retained by this cursor after use.
class NativeJsonlLines {
public:
    static constexpr std::size_t byte_limit=1024*1024;
    static constexpr std::size_t row_limit=4098;
    enum class Step { row, done, invalid };
private:
    std::string_view bytes_;
    std::size_t next_=0,rows_=0,examined_=0;
    bool valid_=false;
public:
    explicit NativeJsonlLines(std::string_view bytes) noexcept:bytes_(bytes) {
        if(bytes.size()==0||bytes.size()>byte_limit||!bytes.data())return;
        // Check the terminal newline up front, as the actual old
        // envelope did. It is already counted; don't inspect it twice.
        ++examined_;
        valid_=bytes.data()[bytes.size()-1]=='\n';
    }
    [[nodiscard]] bool valid()const noexcept{return valid_;}
    [[nodiscard]] std::size_t rows()const noexcept{return rows_;}
    [[nodiscard]] std::size_t bytes_examined()const noexcept{return examined_;}
    Step next(std::string_view& row)noexcept {
        if(!valid_)return Step::invalid;
        if(next_==bytes_.size())return Step::done;
        if(rows_==row_limit){valid_=false;return Step::invalid;}
        const std::size_t begin=next_;
        const char* const data=bytes_.data();
        const std::size_t last=bytes_.size()-1;
        while(next_<last){
            const char byte=data[next_++];++examined_;
            // Literal NUL is not a legal JSON line byte; the escaped
            // sequence remains normal JSON source for the real parser.
            if(byte==0){valid_=false;return Step::invalid;}
            if(byte=='\n'){
                const std::size_t count=next_-begin-1;
                if(count==0){valid_=false;return Step::invalid;}
                row=std::string_view(data+begin,count);++rows_;
                return Step::row;
            }
        }
        // Last byte is the prechecked terminal newline (no duplicate visit).
        const std::size_t count=last-begin;
        if(count==0){valid_=false;return Step::invalid;}
        next_=bytes_.size();row=std::string_view(data+begin,count);++rows_;
        return Step::row;
    }
};
}
