// SPDX-License-Identifier: Apache-2.0
// Actual shared formal parser, no mock compiler or proof receipt.
#include "../src/formal_arguments.hpp"
using cx::formal::CommandRequest;
using cx::formal::ParseState;
int main() {
    CommandRequest q;std::string reason;
    if(cx::formal::parse_arguments({"cx","strict","observe","provider.cpp","consumer.cpp","--cxc","/sdk/bin/cxc","--out","evidence","--include","a","--include=b","--json"},q,reason)!=ParseState::ready)return 1;
    if(q.operation!="observe"||q.sources.size()!=2||q.sources[0].compare("provider.cpp")!=0||q.sources[1].compare("consumer.cpp")!=0||q.compiler!="/sdk/bin/cxc"||
       q.output!="evidence"||q.includes.size()!=2||q.includes[0].compare("a")!=0||q.includes[1].compare("b")!=0||q.edition!="23"||!q.json)return 2;
    if(cx::formal::parse_arguments({"cx","strict","check","input.cpp","--cxc=/sdk/bin/cxc","--out=new","--edition","26"},q,reason)!=ParseState::ready)return 3;
    if(q.operation!="check"||q.sources.size()!=1||q.sources[0].compare("input.cpp")!=0||q.edition!="26"||q.json||!q.includes.empty())return 4;
    using Args=std::vector<std::string>;
    const Args invalids[]={
        {"cx","strict","check","input.cpp","--cxc","/sdk/bin/cxc","--out","new","--backend","gcc"},
        {"cx","strict","observe","only.cpp","--cxc","/sdk/bin/cxc","--out","new"},
        {"cx","strict","check","a.cpp","b.cpp","--out","new"},
        {"cx","strict","observe","a.cpp","b.cpp","--cxc","/sdk/bin/cxc","--out","new","--edition","26"},
        {"cx","strict","check","a.cpp","--cxc","/sdk/bin/cxc","--out","new","--edition","25"},
        {"cx","strict","check","a.cpp","--cxc","/sdk/bin/cxc","--cxc","/sdk/bin/cxc","--out","new"},
        {"cx","strict","check","a.cpp","--cxc","--out","new"},
        {"cx","strict","check","a.cpp","--out","new"},
        {"cx","strict","check","a.cpp","--cxc","/sdk/bin/cxc","--out="},
        {"cx","strict","check","a.cpp","--cxc","/sdk/bin/cxc","--out","new","--json=bad"},
        {"cx","strict","check","a.cpp","--cxc","/sdk/bin/cxc","--out","new","--","-O3"}
    };
    for(const auto& args:invalids)if(cx::formal::parse_arguments(args,q,reason)!=ParseState::invalid||reason.empty())return 5;
    if(cx::formal::parse_arguments({"cx","strict","--help"},q,reason)!=ParseState::help)return 6;
    if(cx::formal::parse_arguments({"cx","strict","--json=false","check","a.cpp","--cxc","/sdk/bin/cxc","--out","new"},q,reason)!=ParseState::ready||q.json)return 7;
    const char nul[]={'a','\0','b'};Args bad={"cx","strict","check",std::string(nul,3),"--cxc","/sdk/bin/cxc","--out","new"};
    if(cx::formal::parse_arguments(bad,q,reason)!=ParseState::invalid)return 8;
    Args many={"cx","strict","check","a.cpp","--cxc","/sdk/bin/cxc","--out","new"};
    for(int i=0;i<33;++i){many.push_back("--include");many.push_back("a");}
    if(cx::formal::parse_arguments(many,q,reason)!=ParseState::invalid)return 9;
    if(cx::formal::parse_arguments({"cx","strict","inspect","receipt.json","--next"},q,reason)!=ParseState::ready||
       q.operation!="inspect"||q.receipts.size()!=1||q.receipts[0]!="receipt.json"||!q.next||q.json||!q.sources.empty())return 10;
    if(cx::formal::parse_arguments({"cx","strict","compare","old.json","new.json","--json"},q,reason)!=ParseState::ready||
       q.operation!="compare"||q.receipts.size()!=2||q.receipts[0]!="old.json"||q.receipts[1]!="new.json"||!q.json||q.next)return 11;
    if(cx::formal::parse_arguments({"cx","strict","rules","receipt.json"},q,reason)!=ParseState::ready||
       q.operation!="rules"||q.receipts.size()!=1||q.receipts[0]!="receipt.json"||q.json||q.next)return 12;
    const Args invalid_views[]={
        {"cx","formal","observe","a.cpp","b.cpp","--cxc","/sdk/bin/cxc","--out","new"},
        {"cx","strict","strict","a.cpp","--cxc","/sdk/bin/cxc","--out","new"},
        {"cx","strict","strict","--help"},
        {"cx","strict","inspect"},
        {"cx","strict","inspect","a","b"},
        {"cx","strict","inspect","a","--cxc","/sdk/bin/cxc"},
        {"cx","strict","inspect","a","--out","new"},
        {"cx","strict","inspect","a","--edition","23"},
        {"cx","strict","inspect","a","--include","p"},
        {"cx","strict","inspect","a","--next","--json"},
        {"cx","strict","inspect","a","--next","--next"},
        {"cx","strict","inspect","a","--next=true"},
        {"cx","strict","compare","a"},
        {"cx","strict","compare","a","b","--next"},
        {"cx","strict","rules","a","--next"},
        {"cx","strict","check","a.cpp","--cxc","/sdk/bin/cxc","--out","new","--next"},
        {"cx","strict","rules",""}
    };
    for(const auto& args:invalid_views)if(cx::formal::parse_arguments(args,q,reason)!=ParseState::invalid||reason.empty())return 13;
    if(cx::formal::parse_arguments({"cx","strict","inventory","cxc.json","cx.json","--json"},q,reason)!=ParseState::ready||
       q.operation!="inventory"||q.manifests.size()!=2||q.manifests[0]!="cxc.json"||q.manifests[1]!="cx.json"||
       !q.json||!q.receipts.empty()||!q.sources.empty())return 14;
    const Args invalid_inventory[]={
        {"cx","strict","inventory"}, {"cx","strict","inventory",""},
        {"cx","strict","inventory","a","--cxc","/sdk/bin/cxc"},
        {"cx","strict","inventory","a","--out","new"},
        {"cx","strict","inventory","a","--edition","23"},
        {"cx","strict","inventory","a","--include","p"},
        {"cx","strict","inventory","a","--next"},
        {"cx","strict","inventory","a","--receipt","r"}
    };
    for(const auto& args:invalid_inventory)if(cx::formal::parse_arguments(args,q,reason)!=ParseState::invalid||reason.empty())return 15;
    Args manifest_many={"cx","strict","inventory"};
    for(int i=0;i<9;++i)manifest_many.push_back("a.json");
    if(cx::formal::parse_arguments(manifest_many,q,reason)!=ParseState::invalid)return 16;
    if(cx::formal::parse_arguments({"cx","strict","check","provider.cpp","consumer.cpp","--cxc","/sdk/bin/cxc","--out","new","--json"},q,reason)!=ParseState::ready||
       q.operation!="check"||q.sources.size()!=2||q.sources[0]!="provider.cpp"||q.sources[1]!="consumer.cpp"||!q.json||q.no_exceptions)return 17;
    Args grouped={"cx","strict","check","--cxc","/sdk/bin/cxc","--out","new"};
    for(int i=0;i<32;++i)grouped.push_back("source.cpp");
    if(cx::formal::parse_arguments(grouped,q,reason)!=ParseState::ready||q.sources.size()!=32)return 18;
    grouped.push_back("extra.cpp");
    if(cx::formal::parse_arguments(grouped,q,reason)!=ParseState::invalid)return 19;
    if(cx::formal::parse_arguments({"cx","strict","check","provider.cpp","consumer.cpp","--cxc","/sdk/bin/cxc","--out","new","--no-exceptions"},q,reason)!=ParseState::ready||
       !q.no_exceptions||q.sources.size()!=2)return 20;
    if(cx::formal::parse_arguments({"cx","strict","check","provider.cpp","consumer.cpp","--cxc","/sdk/bin/cxc","--out","new"},q,reason)!=ParseState::ready||q.no_exceptions)return 21;
    const Args invalid_profile[]={
        {"cx","strict","check","a.cpp","b.cpp","--cxc","/sdk/bin/cxc","--out","new","--no-exceptions","--no-exceptions"},
        {"cx","strict","check","a.cpp","b.cpp","--cxc","/sdk/bin/cxc","--out","new","--no-exceptions=false"},
        {"cx","strict","check","a.cpp","--cxc","/sdk/bin/cxc","--out","new","--no-exceptions"},
        {"cx","strict","observe","a.cpp","b.cpp","--cxc","/sdk/bin/cxc","--out","new","--no-exceptions"},
        {"cx","strict","inspect","a","--no-exceptions"},
        {"cx","strict","compare","a","b","--no-exceptions"},
        {"cx","strict","rules","a","--no-exceptions"},
        {"cx","strict","inventory","a","--no-exceptions"},
        {"cx","strict","check","a.cpp","b.cpp","--cxc","/sdk/bin/cxc","--out","new","-fno-exceptions"}
    };
    for(const auto& args:invalid_profile)if(cx::formal::parse_arguments(args,q,reason)!=ParseState::invalid||reason.empty())return 22;
    // Help needs no source group. Syntax and operation names still have to parse.
    if(cx::formal::parse_arguments({"cx","strict","check","--no-exceptions","--help","--json"},q,reason)!=ParseState::help||
       !q.json||!q.no_exceptions||!q.sources.empty())return 23;
    if(cx::formal::parse_arguments({"cx","strict","--help","--no-exceptions"},q,reason)!=ParseState::help)return 24;
    if(cx::formal::parse_arguments({"cx","strict","check","--no-exceptions","--no-exceptions","--help"},q,reason)!=ParseState::invalid||
       cx::formal::parse_arguments({"cx","strict","unknown","--help","--no-exceptions"},q,reason)!=ParseState::invalid)return 25;
    return 42;
}
