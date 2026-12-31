// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "owned_text.hpp"
#include <array>
#include <limits>
#include <optional>
namespace cx {
enum class Utf8StreamErrorCode { invalid_sequence,truncated,output_limit,closed };
struct Utf8StreamError { Utf8StreamErrorCode code;std::size_t offset; };
// Emits only complete Unicode scalar sequences. Prior successful chunks stay
// owned by their callers; incomplete tails occupy at most four bytes.
class IncrementalUtf8Text {
    std::array<char,4> pending_{};
    unsigned count_=0,width_=0;
    std::size_t offset_=0,sequence_start_=0,emitted_=0,limit_;
    bool closed_=false;
    std::optional<Utf8StreamError> error_;
    std::unexpected<Utf8StreamError> fail(Utf8StreamErrorCode code,std::size_t offset){
        error_=Utf8StreamError{code,offset};return std::unexpected(*error_);
    }
public:
    explicit IncrementalUtf8Text(std::size_t output_limit=std::numeric_limits<std::size_t>::max()):limit_(output_limit){}
    Result<Text,Utf8StreamError> feed(Bytes bytes){
        if(error_)return std::unexpected(*error_);
        if(closed_)return fail(Utf8StreamErrorCode::closed,offset_);
        std::string out;
        for(auto raw:bytes){
            auto value=std::to_integer<unsigned char>(raw);
            if(offset_==std::numeric_limits<std::size_t>::max())return fail(Utf8StreamErrorCode::output_limit,offset_);
            const auto at=offset_++;
            if(!count_){
                sequence_start_=at;
                width_=value<0x80?1:value>=0xc2&&value<=0xdf?2:value>=0xe0&&value<=0xef?3:value>=0xf0&&value<=0xf4?4:0;
                if(!width_)return fail(Utf8StreamErrorCode::invalid_sequence,at);
            }else if((value&0xc0)!=0x80)return fail(Utf8StreamErrorCode::invalid_sequence,sequence_start_);
            pending_[count_++]=static_cast<char>(value);
            if(count_==width_){
                const auto scalar=std::string_view(pending_.data(),count_);
                if(!TextView::check(scalar))return fail(Utf8StreamErrorCode::invalid_sequence,sequence_start_);
                if(count_>limit_-emitted_)return fail(Utf8StreamErrorCode::output_limit,sequence_start_);
                out.append(scalar);emitted_+=count_;count_=0;
            }
        }
        auto text=Text::from_utf8(out);
        if(!text)return fail(Utf8StreamErrorCode::invalid_sequence,offset_);
        return std::move(*text);
    }
    Result<void,Utf8StreamError> finish(){
        if(error_)return std::unexpected(*error_);
        if(closed_)return {};
        if(count_)return fail(Utf8StreamErrorCode::truncated,sequence_start_);
        closed_=true;return {};
    }
};
}
