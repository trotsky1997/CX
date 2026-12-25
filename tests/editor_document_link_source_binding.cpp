// SPDX-License-Identifier: Apache-2.0
#include "editor_document_link_source_binding_fixture.hpp"
using namespace link_binding_fixture;
int main(){
    auto s=session("exact");const auto rows=query(s,3).at("result");
    require(rows.size()==2&&rows[0]["range"]==range(0,7,11)&&rows[0]["target"]=="file:///workspace/eager.hpp","explicit eager link lost");
    require(!rows[1].contains("target")&&resolve(s,rows[1])["result"]["target"]=="file:///workspace/deferred.hpp","explicit deferred link lost");
    require(query(s,3.0)==Json{{"error",-32802}},"float request accepted");
    auto bad=rows[1];bad["data"]["version"]=3.0;
    require(resolve(s,bad)==Json{{"error",-32802}},"float resolution version accepted");
    bad=rows[1];bad["data"]["snapshot"]=12.0;
    require(resolve(s,bad)==Json{{"error",-32802}},"float resolution snapshot accepted");
    for(string state:{"missing-text","old-text","missing-snapshot","float-snapshot"}){
        auto unbound=session(state);
        require(query(unbound)["result"].empty(),"unbound explicit provider row emitted");
        require(resolve(unbound,rows[1])==Json{{"error",-32802}},"unbound deferred link resolved");
    }
    auto lexical=session("missing-text");
    lexical.documents[uri]["text"]="#include \"header.hpp\"\n";
    lexical.documents["file:///workspace/header.hpp"]={{"version",1},{"text",""}};
    const auto source=query(lexical)["result"];
    require(source.size()==1&&source[0]["data"]["provider"]=="cxlsp-source","ordinary source candidate suppressed");
    require(resolve(lexical,source[0])["result"]["target"]=="file:///workspace/header.hpp","source link resolve lost");
    bad=source[0];bad["data"]["version"]=3.0;
    require(resolve(lexical,bad)==Json{{"error",-32802}},"source float version accepted");
}
