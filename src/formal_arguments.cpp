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
bool historical_operation(const std::string& operation)noexcept {
    return operation==inspect_name||operation==compare_name||operation==rules_name;
}
ParseState parse_arguments(const std::vector<std::string>& args,CommandRequest& q,std::string& reason) {
    // Request is fresh, owning all successful argument values; never keep
    // views into argv or a borrowed parser buffer.
    q=CommandRequest{};reason.clear();
    if(args.size()<2||!equals(borrow(args[1]),command_name)||args.size()>128)
        return invalid(reason,"expected cx strict with bounded arguments");
    std::size_t bytes=0;
    for(std::size_t i=2;i<args.size();++i) {
        if(args[i].size()>1024*1024-bytes||args[i].find('\0')!=std::string::npos)
            return invalid(reason,"strict arguments exceed bound or contain NUL");
        bytes+=args[i].size();
    }
    bool cxc=false,out=false,edition=false,help=false;
    for(std::size_t i=2;i<args.size();++i) {
        const auto token=borrow(args[i]);
        if(equals(token,"--help")||equals(token,"-h")){help=true;continue;}
        if(!option(token)) {
            if(q.operation.empty())q.operation=copy(token);
            else {
                if(q.operation==inventory_name){
                    if(q.manifests.size()==inventory_manifest_limit)return invalid(reason,"too many inventory manifests");
                    q.manifests.push_back(copy(token));
                }else if(historical_operation(q.operation)){
                    if(q.receipts.size()==2)return invalid(reason,"strict view accepts at most two receipt paths");
                    q.receipts.push_back(copy(token));
                }else {
                    const auto limit=q.operation==check_name?strict_group_source_limit:2u;
                    if(q.sources.size()==limit)return invalid(reason,"strict source count exceeds operation bound");
                    q.sources.push_back(copy(token));
                }
            }
            continue;
        }
        std::size_t split=0;
        while(split<token.size()&&token.data()[split]!='=')++split;
        const auto key=View(token.data(),split);const bool attached=split<token.size();
        View value;
        if(attached)value=View(token.data()+split+1,token.size()-split-1);
        if(equals(key,no_exceptions_option)){
            if(attached||q.no_exceptions)return invalid(reason,"invalid or duplicate --no-exceptions");
            q.no_exceptions=true;continue;
        }
        if(equals(key,next_option)){
            if(attached||q.next)return invalid(reason,"invalid or duplicate --next");
            q.next=true;continue;
        }
        if(equals(key,json_option)) {
            if(!attached)q.json=true;
            else {const int b=cli::token_boolean(value.data(),value.size());if(b<0){q.json=true;return invalid(reason,"invalid --json value");}q.json=b!=0;}
            continue;
        }
        const bool is_cxc=equals(key,cxc_option),is_out=equals(key,out_option),
           is_edition=equals(key,edition_option),is_include=equals(key,include_option);
        if(!is_cxc&&!is_out&&!is_edition&&!is_include)return invalid(reason,"unknown strict option");
        if(!attached) {
            if(i+1==args.size()||option(borrow(args[i+1])))return invalid(reason,"strict option requires a value");
            value=borrow(args[++i]);
        }
        if(value.empty())return invalid(reason,"strict option value must not be empty");
        if(is_include) {
            if(q.includes.size()==32)return invalid(reason,"too many strict include directories");
            q.includes.push_back(copy(value));continue;
        }
        if(is_cxc){if(cxc)return invalid(reason,"duplicate --cxc");cxc=true;q.compiler=copy(value);}
        else if(is_out){if(out)return invalid(reason,"duplicate --out");out=true;q.output=copy(value);}
        else {if(edition)return invalid(reason,"duplicate --edition");edition=true;q.edition=copy(value);}
    }
    if(q.no_exceptions&&(q.operation!=check_name||q.sources.size()<2))
        return invalid(reason,"--no-exceptions requires a grouped check");
    if(help){
        if(!q.operation.empty()&&q.operation!=observe_name&&q.operation!=check_name&&q.operation!=inventory_name&&!historical_operation(q.operation))
            return invalid(reason,"unknown strict operation");
        return ParseState::help;
    }
    if(q.operation==inventory_name){
        if(cxc||out||edition||q.next||!q.includes.empty()||!q.sources.empty()||!q.receipts.empty())
            return invalid(reason,"inventory accepts manifest paths and --json only");
        if(q.manifests.empty())return invalid(reason,"inventory requires at least one manifest");
        for(const auto& path:q.manifests)if(path.empty())return invalid(reason,"empty inventory manifest path");
        return ParseState::ready;
    }
    if(historical_operation(q.operation)) {
        if(cxc||out||edition||!q.includes.empty()||!q.sources.empty())
            return invalid(reason,"historical views do not accept compiler options");
        if(q.receipts.size()!=(q.operation==compare_name?2u:1u))
            return invalid(reason,"compare requires two receipt paths; inspect and rules require one");
        for(const auto& path:q.receipts)if(path.empty())return invalid(reason,"empty receipt path");
        if(q.next&&(q.operation!=inspect_name||q.json))
            return invalid(reason,"--next is an inspect text option, exclusive with --json");
        return ParseState::ready;
    }
    const bool observe=q.operation==observe_name,is_check=q.operation==check_name;
    if(!observe&&!is_check)return invalid(reason,"strict operation must be check, observe, inspect, compare, rules or inventory");
    if(q.next)return invalid(reason,"--next is only for inspect");
    if((observe&&q.sources.size()!=2)||(!observe&&(q.sources.empty()||q.sources.size()>strict_group_source_limit)))
        return invalid(reason,"observe requires two ordered sources; check requires one to 32 ordered sources");
    for(const auto& s:q.sources)if(s.empty())return invalid(reason,"empty strict source");
    if(!cxc||!out)return invalid(reason,"check and observe require --cxc and --out");
    if(q.edition!="23"&&q.edition!="26"&&q.edition!="29")return invalid(reason,"unsupported C++ edition");
    if(observe&&q.edition!="23")return invalid(reason,"observe requires C++23");
    return ParseState::ready;
}
std::string help_text() {
    std::string text=command_description;
    text+="\n\ncx strict observe PROVIDER CONSUMER --cxc PREFIX/bin/cxc --out NEW_DIRECTORY\n";
    text+="cx strict check SOURCE [SOURCE ...] --cxc PREFIX/bin/cxc --out NEW_DIRECTORY\ncx strict inspect RECEIPT [--next|--json]\ncx strict compare OLD NEW [--json]\ncx strict rules RECEIPT [--json]\ncx strict inventory MANIFEST [MANIFEST ...] [--json]\n\nCOMPILER OPTIONS (check and observe only)\n";
    text+="  ";text+=cxc_option;text+=" PATH  ";text+=cxc_description;
    text+="\n  ";text+=out_option;text+=" PATH  ";text+=out_description;
    text+="\n  ";text+=edition_option;text+=" 23|26|29  ";text+=edition_description;
    text+="\n  ";text+=include_option;text+=" PATH (repeat)  ";text+=include_description;
    text+="\n  ";text+=no_exceptions_option;text+="  ";text+=no_exceptions_description;
    text+="\n\nCOMMON OPTIONS\n  ";text+=json_option;text+="  ";text+=json_description;
    text+="\n  --next  Historical inspect frontier (text only)\n  -h, --help\n";return text;
}
} // namespace cx::formal
