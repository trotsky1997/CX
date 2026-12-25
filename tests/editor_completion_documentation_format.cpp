// SPDX-License-Identifier: Apache-2.0
#include "editor_completion_documentation_format_fixture.hpp"
using namespace completion_docs_fixture;
int main(){
    auto s=session(); const auto legacy=project(s,nullptr);
    const auto modern=project(s,Json::array({"markdown","plaintext"}));
    require(legacy.size()==5&&modern.size()==5,"candidate count");
    const auto expected_legacy=Json::array({plain.at("value"),nullptr,"legacy string",nullptr,nullptr});
    require(doc_values(legacy)==expected_legacy,"legacy documentation");
    require(doc_values(modern)==Json::array({plain,markdown,"legacy string",nullptr,nullptr}),"markup negotiation");
    for(auto i=0u;i<modern.size();++i){
        auto a=modern[i],b=legacy[i];a.erase("documentation");b.erase("documentation");
        require(a==b,"documentation altered edit or identity");
    }
    require(doc_values(project(s,Json::array({"plaintext"})))==Json::array({plain,nullptr,"legacy string",nullptr,nullptr}),"plaintext-only negotiation");
    require(doc_values(project(s,Json::array({"markdown"})))==Json::array({plain.at("value"),markdown,"legacy string",nullptr,nullptr}),"markdown-only negotiation");
    require(doc_values(project(s,"markdown"))==expected_legacy,"malformed support");
    s.client_capabilities["textDocument"]["completion"]["completionItem"]["resolveSupport"]={{"properties",Json::array({"detail","documentation"})}};
    auto eager=project(s,Json::array({"markdown","plaintext"}));auto deferred=eager;defer_completion_metadata(s,deferred);
    require(doc_values(deferred)==Json::array({nullptr,nullptr,nullptr,nullptr,nullptr}),"defer did not remove documentation");
    for(auto i=0u;i<eager.size();++i)require(resolve_completion_item(s,deferred[i])==eager[i],"deferred representation diverged");
    eager=project(s,Json::array({"plaintext"}));deferred=eager;defer_completion_metadata(s,deferred);
    require(resolve_completion_item(s,deferred[1])==eager[1]&&!eager[1].contains("documentation"),"resolve restored unsupported Markdown");
}
