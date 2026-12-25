// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_workspace_diagnostic_progress.hpp"
#include <stdexcept>
namespace workspace_progress_fixture{
using namespace cx;
using namespace cx::editor;
inline void require(bool c,const char* m){if(!c)throw std::runtime_error(m);}
inline Session session(){
    Session s;s.snapshot=9;
    const string uri="file:///workspace/live.cpp";
    s.documents[uri]={{"version",1},{"text","int value;"}};
    s.facts={{"documents",Json::object()},
        {"limitations",Json::array({{{"phase","diagnostic_notifications"},{"uri",uri},{"message","old"}}})}};
    for(int i=0;i<4;++i)
        s.workspace_diagnostic_results["file:///workspace/closed"+std::to_string(i)+".cpp"]={{"resultId","old"},{"closed",false}};
    return s;
}
inline Json run(Session& s,const string& cancel_on){
    Json events=Json::array();bool cancel=cancel_on=="before";
    const auto params=Json{{"workDoneToken","work"},{"partialResultToken","partial"}};
    try{
        const auto report=native_workspace_diagnostics_with_progress(s,params,[&](const Json& note){
            events.push_back(note);
            const auto& p=note.at("params"); const auto& value=p.at("value");
            if(p.at("token")=="partial"&&cancel_on=="partial")cancel=true;
            if(p.at("token")=="work"&&value.at("kind")==cancel_on)cancel=true;
        },[&]{return cancel;},2);
        return {{"events",events},{"response",report}};
    }catch(const RpcFault& fault){return {{"events",events},{"error",fault.code}};}
}
inline Json kinds(const Json& result){
    Json out=Json::array();
    for(const auto& n:result.at("events")){
        require(n.at("method")=="$/progress"&&n.at("jsonrpc")=="2.0","unexpected notification");
        const auto& p=n.at("params");const auto& v=p.at("value");
        if(p.at("token")=="partial")out.push_back("partial");
        else{
            require(p.at("token")=="work","unexpected token");
            out.push_back(v.at("kind"));
        }
    }
    return out;
}
inline void check_begin(const Json& result){
    require(result.at("events").at(0).at("params").at("value").at("percentage")==0,"determinate begin missing zero");
}
}
