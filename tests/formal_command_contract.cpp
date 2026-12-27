// SPDX-License-Identifier: Apache-2.0
// Actual shared formal parser, no mock compiler or proof receipt.
#include "../src/formal_arguments.hpp"
using cx::formal::CommandRequest;
using cx::formal::ParseState;
int main() {
    CommandRequest q;std::string reason;
    if(cx::formal::parse_arguments({"cx","formal","observe","provider.cpp","consumer.cpp","--cxc","/sdk/bin/cxc","--out","evidence","--include","a","--include=b","--json"},q,reason)!=ParseState::ready)return 1;
    if(q.operation!="observe"||q.sources.size()!=2||q.sources[0].compare("provider.cpp")!=0||q.sources[1].compare("consumer.cpp")!=0||q.compiler!="/sdk/bin/cxc"||
       q.output!="evidence"||q.includes.size()!=2||q.includes[0].compare("a")!=0||q.includes[1].compare("b")!=0||q.edition!="23"||!q.json)return 2;
    if(cx::formal::parse_arguments({"cx","formal","strict","input.cpp","--cxc=/sdk/bin/cxc","--out=new","--edition","26"},q,reason)!=ParseState::ready)return 3;
    if(q.operation!="strict"||q.sources.size()!=1||q.sources[0].compare("input.cpp")!=0||q.edition!="26"||q.json||!q.includes.empty())return 4;
    using Args=std::vector<std::string>;
    const Args invalids[]={
        {"cx","formal","strict","input.cpp","--cxc","/sdk/bin/cxc","--out","new","--backend","gcc"},
        {"cx","formal","observe","only.cpp","--cxc","/sdk/bin/cxc","--out","new"},
        {"cx","formal","strict","a.cpp","b.cpp","--cxc","/sdk/bin/cxc","--out","new"},
        {"cx","formal","observe","a.cpp","b.cpp","--cxc","/sdk/bin/cxc","--out","new","--edition","26"},
        {"cx","formal","strict","a.cpp","--cxc","/sdk/bin/cxc","--out","new","--edition","25"},
        {"cx","formal","strict","a.cpp","--cxc","/sdk/bin/cxc","--cxc","/sdk/bin/cxc","--out","new"},
        {"cx","formal","strict","a.cpp","--cxc","--out","new"},
        {"cx","formal","strict","a.cpp","--out","new"},
        {"cx","formal","strict","a.cpp","--cxc","/sdk/bin/cxc","--out="},
        {"cx","formal","strict","a.cpp","--cxc","/sdk/bin/cxc","--out","new","--json=bad"},
        {"cx","formal","strict","a.cpp","--cxc","/sdk/bin/cxc","--out","new","--","-O3"}
    };
    for(const auto& args:invalids)if(cx::formal::parse_arguments(args,q,reason)!=ParseState::invalid||reason.empty())return 5;
    if(cx::formal::parse_arguments({"cx","formal","--help"},q,reason)!=ParseState::help)return 6;
    if(cx::formal::parse_arguments({"cx","formal","--json=false","strict","a.cpp","--cxc","/sdk/bin/cxc","--out","new"},q,reason)!=ParseState::ready||q.json)return 7;
    const char nul[]={'a','\0','b'};Args bad={"cx","formal","strict",std::string(nul,3),"--cxc","/sdk/bin/cxc","--out","new"};
    if(cx::formal::parse_arguments(bad,q,reason)!=ParseState::invalid)return 8;
    Args many={"cx","formal","strict","a.cpp","--cxc","/sdk/bin/cxc","--out","new"};
    for(int i=0;i<33;++i){many.push_back("--include");many.push_back("a");}
    if(cx::formal::parse_arguments(many,q,reason)!=ParseState::invalid)return 9;
    return 42;
}
