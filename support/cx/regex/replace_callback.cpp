// SPDX-License-Identifier: Apache-2.0
#include <cx/regex/replace_callback.hpp>

namespace cx {
namespace {
std::unexpected<RegexReplaceCallbackError> failure(RegexError error) {
    return std::unexpected(RegexReplaceCallbackError{RegexReplaceCallbackError::Kind::regex_error,error,{}});
}
bool append(std::string& out,std::string_view value,std::size_t max) {
    if(value.size()>max-out.size())return false;
    out.append(value);
    return true;
}
}
Result<std::string,RegexReplaceCallbackError> regex_replace_callback(const Regex& regex,TextView input,
    const RegexReplaceCallback& callback,std::size_t max_replacements) {
    if(!callback)return std::unexpected(RegexReplaceCallbackError{
        RegexReplaceCallbackError::Kind::callback_error,{},"Replacement callback is empty"});
    const auto bytes=input.utf8();
    const auto& options=regex.options();
    std::string output;
    std::size_t copied=0,search=0,count=0;
    while(!max_replacements || count<max_replacements) {
        auto found=regex.search(input,search);
        if(!found)return failure(found.error());
        if(!*found)break;
        const auto& match=**found;
        const auto begin=match.whole.begin,end=match.whole.end;
        if(begin<copied||end<begin||end>bytes.size())
            return failure({RegexErrorCode::invalid_range,begin,true});
        if(count>=options.max_matches)return failure({RegexErrorCode::match_limit,begin,true});
        if(!append(output,bytes.substr(copied,begin-copied),options.max_output_bytes))
            return failure({RegexErrorCode::output_limit,begin,true});
        std::vector<TextView> captures;
        auto whole=input.slice_bytes(begin,end-begin);
        if(!whole)return failure({RegexErrorCode::invalid_range,begin,true});
        captures.push_back(*whole);
        for(const auto& group:match.groups) {
            if(!group.matched){captures.push_back({});continue;}
            if(group.end<group.begin||group.end>bytes.size())return failure({RegexErrorCode::invalid_range,group.begin,true});
            auto view=input.slice_bytes(group.begin,group.end-group.begin);
            if(!view)return failure({RegexErrorCode::invalid_range,group.begin,true});
            captures.push_back(*view);
        }
        auto replacement=callback(*whole,captures);
        if(!replacement)return std::unexpected(RegexReplaceCallbackError{
            RegexReplaceCallbackError::Kind::callback_error,{},std::move(replacement.error())});
        if(!append(output,*replacement,options.max_output_bytes))
            return failure({RegexErrorCode::output_limit,begin,true});
        ++count;copied=end;
        if(begin!=end){search=end;continue;}
        if(end==bytes.size())break;
        search=end+1;
        while(search<bytes.size() && (static_cast<unsigned char>(bytes[search])&0xc0)==0x80)++search;
    }
    if(!append(output,bytes.substr(copied),options.max_output_bytes))
        return failure({RegexErrorCode::output_limit,copied,true});
    return output;
}
}

