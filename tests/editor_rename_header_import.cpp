// SPDX-License-Identifier: Apache-2.0
#include "editor_include_graph.hpp"
#include "editor_protocol.hpp"
#include <stdexcept>
using namespace cx;
using namespace cx::editor;
void require(bool c,const char* m){if(!c)throw std::runtime_error(m);}
int main(){
    Session s;
    s.root=fs::path("/tmp/cx-header-import-plan");
    const auto uri=[&](const char* p){return document_file_uri(s.root/p);};
    const auto source=uri("src/main.cpp"),header=uri("inc/a.hpp"),moved=uri("include/b.hpp");
    const auto csource=uri("src/main.c");
    const string text="/* 😀 */ #include \"../inc/a.hpp\"\r\n"
        "import \"../inc/a.hpp\";\r\nexport import \"../inc/a.hpp\";\r\n"
        "import <../inc/a.hpp>;\r\nmodule \"../inc/a.hpp\";\r\n// import \"../inc/a.hpp\";\r\n"
        "#define IMPORT import \"../inc/a.hpp\";\r\n"
        "const auto raw=R\"tag(\nimport \"../inc/a.hpp\";\n)tag\";\n";
    s.documents[source]={{"uri",source},{"version",7},{"text",text},{"languageId","cpp"}};
    s.documents[header]={{"uri",header},{"version",4},{"text","#pragma once"},{"languageId","cpp"}};
    s.documents[csource]={{"uri",csource},{"version",6},{"text","import \"../inc/a.hpp\";\n"},{"languageId","c"}};
    s.client_capabilities["workspace"]["workspaceEdit"]["documentChanges"]=true;
    const auto docs=s.documents;
    const Json params={{"files",Json::array({{{"oldUri",header},{"newUri",moved}}})}};
    auto plan=rename_file_includes(s,params);
    require(plan["documentChanges"].size()==1,"unexpected source document changes");
    const auto& change=plan["documentChanges"][0];
    require(change["textDocument"]==Json({{"uri",source},{"version",7}}),"source binding changed");
    const auto& edits=change["edits"];
    require(edits.size()==3,"eligible include/header-import path edits missing");
    auto start=std::size_t(0);
    for(std::size_t i=0;i<3;++i) {
        start=text.find("../inc/a.hpp",start);
        const auto end=start+string("../inc/a.hpp").size();
        const Json range={{"start",offset_position(text,start)},{"end",offset_position(text,end)}};
        require(edits[i]["range"]==range&&edits[i]["newText"]=="../include/b.hpp","edit not exact quoted path payload");
        start=end;
    }
    require(s.documents==docs,"planner mutated open source");
    s.client_capabilities=Json::object();
    plan=rename_file_includes(s,params);
    require(plan["changes"][source].size()==3 && !plan["changes"].contains(csource),"legacy changes mismatch");
}
