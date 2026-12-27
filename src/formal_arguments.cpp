// SPDX-License-Identifier: Apache-2.0
#include "formal_arguments.hpp"
#include "cli_token_routes.hpp"
#include <string_view>

namespace cx::formal {
namespace {
using View=std::string_view;
template<std::size_t N> bool equals(View v,const char (&s)[N])noexcept {
    return cli::token_equal(v.data(),v.size(),s,N-1);
}
View borrow(const std::string& s)noexcept{return View(s.data(),s.size());}
bool option(View v)noexcept{return !v.empty()&&v.data()[0]=='-';}
std::string copy(View v){return std::string(v.data(),v.size());}
ParseState invalid(std::string& reason,const char* message) {reason=message;return ParseState::invalid;}
}
ParseState parse_arguments(const std::vector<std::string>& args,CommandRequest& q,std::string& reason) {
    // Request is fresh, owning all successful argument values; never keep
    // views into argv or a borrowed parser buffer.
    q=CommandRequest{};reason.clear();
    if(args.size()<2||!equals(borrow(args[1]),command_name)||args.size()>128)
        return invalid(reason,"expected cx formal with bounded arguments");
    std::size_t bytes=0;
    for(std::size_t i=2;i<args.size();++i) {
        if(args[i].size()>1024*1024-bytes||args[i].find('\0')!=std::string::npos)
            return invalid(reason,"formal arguments exceed bound or contain NUL");
        bytes+=args[i].size();
    }
    bool cxc=false,out=false,edition=false,help=false;
    for(std::size_t i=2;i<args.size();++i) {
        const auto token=borrow(args[i]);
        if(equals(token,"--help")||equals(token,"-h")){help=true;continue;}
        if(!option(token)) {
            if(q.operation.empty())q.operation=copy(token);
            else {if(q.sources.size()==2)return invalid(reason,"formal accepts at most two sources");q.sources.push_back(copy(token));}
            continue;
        }
        std::size_t split=0;
        while(split<token.size()&&token.data()[split]!='=')++split;
        const auto key=View(token.data(),split);const bool attached=split<token.size();
        View value;
        if(attached)value=View(token.data()+split+1,token.size()-split-1);
        if(equals(key,json_option)) {
            if(!attached)q.json=true;
            else {const int b=cli::token_boolean(value.data(),value.size());if(b<0){q.json=true;return invalid(reason,"invalid --json value");}q.json=b!=0;}
            continue;
        }
        const bool is_cxc=equals(key,cxc_option),is_out=equals(key,out_option),
           is_edition=equals(key,edition_option),is_include=equals(key,include_option);
        if(!is_cxc&&!is_out&&!is_edition&&!is_include)return invalid(reason,"unknown formal option");
        if(!attached) {
            if(i+1==args.size()||option(borrow(args[i+1])))return invalid(reason,"formal option requires a value");
            value=borrow(args[++i]);
        }
        if(value.empty())return invalid(reason,"formal option value must not be empty");
        if(is_include) {
            if(q.includes.size()==32)return invalid(reason,"too many formal include directories");
            q.includes.push_back(copy(value));continue;
        }
        if(is_cxc){if(cxc)return invalid(reason,"duplicate --cxc");cxc=true;q.compiler=copy(value);}
        else if(is_out){if(out)return invalid(reason,"duplicate --out");out=true;q.output=copy(value);}
        else {if(edition)return invalid(reason,"duplicate --edition");edition=true;q.edition=copy(value);}
    }
    if(help)return ParseState::help;
    const bool observe=q.operation==observe_name,is_strict=q.operation==strict_name;
    if(!observe&&!is_strict)return invalid(reason,"formal operation must be observe or strict");
    if(q.sources.size()!=(observe?2u:1u))return invalid(reason,"observe requires two ordered sources; strict requires one");
    for(const auto& s:q.sources)if(s.empty())return invalid(reason,"empty formal source");
    if(!cxc||!out)return invalid(reason,"formal requires --cxc and --out");
    if(q.edition!="23"&&q.edition!="26"&&q.edition!="29")return invalid(reason,"unsupported formal edition");
    if(observe&&q.edition!="23")return invalid(reason,"observe requires C++23");
    return ParseState::ready;
}
std::string help_text() {
    std::string text=command_description;
    text+="\n\ncx formal observe PROVIDER CONSUMER --cxc PREFIX/bin/cxc --out NEW_DIRECTORY\n";
    text+="cx formal strict SOURCE --cxc PREFIX/bin/cxc --out NEW_DIRECTORY\n\nOPTIONS\n";
    text+="  ";text+=cxc_option;text+=" PATH  ";text+=cxc_description;
    text+="\n  ";text+=out_option;text+=" PATH  ";text+=out_description;
    text+="\n  ";text+=edition_option;text+=" 23|26|29  ";text+=edition_description;
    text+="\n  ";text+=include_option;text+=" PATH (repeat)  ";text+=include_description;
    text+="\n  ";text+=json_option;text+="  ";text+=json_description;
    text+="\n  -h, --help\n";return text;
}
} // namespace cx::formal
