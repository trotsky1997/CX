// SPDX-License-Identifier: Apache-2.0
#include "editor_call_hierarchy.hpp"
#include <stdexcept>
using namespace cx;
using namespace cx::editor;
void require(bool c,const char* m){if(!c)throw std::runtime_error(m);}
Json pos(int line,int character){return {{"line",line},{"character",character}};}
Json range(int line,int a,int b){return {{"start",pos(line,a)},{"end",pos(line,b)}};}
int main(){
    const string uri="file:///calls.cpp",text="foo() bar() baz() \nfoo() bar() baz() \n";
    const Json first={{"deprecated",false},{"symbolId","caller"},{"name","foo"},{"kind",12},{"range",range(0,0,18)},{"selectionRange",range(0,0,3)}};
    const Json second={{"deprecated",true},{"symbolId","callee"},{"name","bar"},{"kind",12},{"range",range(1,0,18)},{"selectionRange",range(1,0,3)}};
    auto edge=[](int begin,int end){return Json{{"callerId","caller"},{"calleeId","callee"},{"range",range(0,begin,end)}};};
    Session s;s.snapshot=9;
    s.documents[uri]={{"uri",uri},{"version",1},{"text",text}};
    s.provider_facts={{"snapshot",9},{"documents",{{uri,{{"version",1},{"sourceText",text},
        {"symbols",Json::array({first,second})},
        {"calls",Json::array({edge(12,15),edge(6,9),edge(6,8),edge(6,9)})}}}}}};
    const auto prepare=[&](int line){
        auto r=native_call_hierarchy(s,"textDocument/prepareCallHierarchy",{{"textDocument",{{"uri",uri}}},{"position",pos(line,1)}});
        require(r.size()==1,"one prepared item");return r[0];
    };
    require(!prepare(0).contains("tags"),"nondeprecated caller has tag");
    require(prepare(1).at("tags")==Json::array({1}),"deprecated callee prepare lacks tag");
    const Json expected=Json::array({range(0,6,8),range(0,6,9),range(0,12,15)});
    auto outgoing=native_call_hierarchy(s,"callHierarchy/outgoingCalls",{{"item",prepare(0)}});
    require(outgoing.size()==1&&outgoing[0]["to"]["data"]["symbolId"]=="callee","callee identity changed");
    require(outgoing[0]["fromRanges"]==expected,"outgoing call ranges not in source order");
    require(outgoing[0]["to"].at("tags")==Json::array({1}),"deprecated outgoing target lacks tag");
    auto incoming=native_call_hierarchy(s,"callHierarchy/incomingCalls",{{"item",prepare(1)}});
    require(incoming.size()==1&&incoming[0]["from"]["data"]["symbolId"]=="caller","caller identity changed");
    require(incoming[0]["fromRanges"]==expected,"incoming call ranges not in source order");
    require(!incoming[0]["from"].contains("tags"),"nondeprecated incoming caller has tag");
    auto& rows=s.provider_facts["documents"][uri]["symbols"];
    rows[0]["deprecated"]=true;
    rows[1].erase("deprecated");
    incoming=native_call_hierarchy(s,"callHierarchy/incomingCalls",{{"item",prepare(1)}});
    require(incoming[0]["from"].at("tags")==Json::array({1}),"deprecated incoming caller lacks tag");
    require(!prepare(1).contains("tags"),"absent metadata created tag");
    rows[1]["deprecated"]=1;
    require(!prepare(1).contains("tags"),"nonboolean metadata created tag");
    const auto previous=prepare(1);
    const auto caller=prepare(0);
    auto current_callee=rows[1];
    current_callee["uri"]="file://localhost/calls.cpp";
    current_callee["version"]=1;
    rows[1]={{"name","scope"},{"version",1},{"uri",uri},{"children",Json::array({current_callee})}};
    require(prepare(1)==previous,"explicit alias/current hierarchy binding lost");
    auto missing_callee=[&](){
        const auto r=native_call_hierarchy(s,"textDocument/prepareCallHierarchy",{{"textDocument",{{"uri",uri}}},{"position",pos(1,1)}});
        require(r.empty(),"noncurrent callee offered");
        require(native_call_hierarchy(s,"callHierarchy/outgoingCalls",{{"item",caller}}).empty(),"noncurrent callee relationship retained");
        require(native_call_hierarchy(s,"callHierarchy/incomingCalls",{{"item",previous}}).empty(),"noncurrent callee item resolved");
    };
    auto& parent=rows[1];
    auto& child=parent["children"][0];
    child["version"]=0;missing_callee();child["version"]=1;
    child["version"]=1.0;missing_callee();child["version"]=1;
    child["uri"]="file:///wrong.cpp";missing_callee();child["uri"]=uri;
    parent["version"]=0;missing_callee();parent["version"]=1;
    parent["uri"]="file:///wrong.cpp";missing_callee();parent.erase("uri");parent.erase("version");
    child.erase("uri");child.erase("version");
    require(prepare(1)==previous && native_call_hierarchy(s,"callHierarchy/outgoingCalls",{{"item",caller}}).size()==1,
        "legacy optional binding or explicit relation lost");
}
