// SPDX-License-Identifier: Apache-2.0
#include "editor_code_lens.hpp"
#include <stdexcept>
using namespace cx;
using namespace cx::editor;
void require(bool c,const char* m){if(!c)throw std::runtime_error(m);}
Json range(int b,int e){return {{"start",{{"line",0},{"character",b}}},{"end",{{"line",0},{"character",e}}}};}
int main(){
    const string uri="file:///source.cpp2",alias="file://localhost/source.cpp2",other="file:///other.cpp";
    const Json document={{"uri",uri},{"version",3},{"text","abcdefghijk"}};
    const auto where=range(0,1), use=range(3,4), last=range(5,6);
    const Json first={{"uri",uri},{"range",use},{"access","read"}};
    const Json other_row={{"uri",other},{"range",use}};
    const Json distinct={{"uri",uri},{"range",last}};
    Json facts={{"version",3},{"symbols",Json::array({
        {{"selectionRange",where},{"identity",{{"provider","fixture"}}},
         {"references",Json::array({first,first,{{"uri",alias},{"range",use},{"access","write"}},other_row,distinct})}}
    })}};
    auto out=prepare_code_lenses(document,facts);
    require(out.size()==1&&out[0]["command"]["title"]=="3 references","duplicate provider reference count");
    require(out[0]["command"]["arguments"][2]==Json::array({first,other_row,distinct}),"distinct identity/order/first metadata");
    Json local={{"version",3},{"declarations",Json::array({{{"selectionRange",where}}})},
        {"occurrences",Json::array({{{"symbol",0},{"range",where}},{{"symbol",0},{"range",use}},
                                    {{"symbol",0},{"range",use}},{{"symbol",0},{"range",last}}})}};
    out=prepare_code_lenses(document,local);
    require(out[0]["command"]["title"]=="2 local references","duplicate lexical observation count");
    // Two distinct generated ranges with supplied source maps can collapse
    // onto one original location. The eager lens counts mapped locations.
    Session s;s.snapshot=9;s.documents[uri]=document;
    const string generated="file:///generated.cpp";
    facts["symbols"][0]["references"]=Json::array({
        {{"uri",generated},{"range",range(0,1)}},{{"uri",generated},{"range",range(2,3)}}
    });
    facts["sourceText"]=document.at("text");
    s.provider_facts={{"snapshot",9},{"documents",{{uri,facts}}}};
    s.facts["sourceMaps"]=Json::array({
        {{"generatedUri",generated},{"generatedRange",range(0,1)},{"originalUri",uri},{"originalRange",use}},
        {{"generatedUri",generated},{"generatedRange",range(2,3)},{"originalUri",uri},{"originalRange",use}}
    });
    out=code_lenses(s,{{"textDocument",{{"uri",uri}}}});
    require(out.size()==1&&out[0]["command"]["title"]=="1 references","mapped duplicate count");
    require(out[0]["command"]["arguments"][2]==Json::array({{{"uri",uri},{"range",use}}}),"mapped reference coordinate");
    const Json child_a={{"name","f"},{"selectionRange",range(0,1)},{"identity",{{"provider","fixture"},{"id","a"}}},
        {"references",Json::array({first,first})}};
    const Json child_b={{"name","f"},{"selectionRange",range(2,3)},{"identity",{{"provider","fixture"},{"id","b"}}},
        {"references",Json::array({distinct,other_row})}};
    facts["symbols"]=Json::array({{{"name","class"},{"children",Json::array({child_a,
        {{"name","nested"},{"children",Json::array({child_b})}}})}}});
    out=prepare_code_lenses(document,facts);
    require(out.size()==2 && out[0]["range"]==range(0,1) && out[1]["range"]==range(2,3),"nested provider rows missing");
    require(out[0]["command"]["title"]=="1 references" && out[1]["command"]["title"]=="2 references","nested references conflated");
    require(prepare_code_lenses(document,facts,1)==Json::array({out[0]}),"nested range limit changed");
    s.provider_facts["documents"][uri]=facts;
    s.facts.erase("sourceMaps");
    const auto params=Json{{"textDocument",{{"uri",uri}}}};
    auto eager=code_lenses(s,params);
    require(eager.size()==2,"public helper omitted nested rows");
    s.client_capabilities["experimental"]["cx"]["deferCodeLenses"]=true;
    auto deferred=code_lenses(s,params);
    require(deferred.size()==2 && !deferred[1].contains("command"),"nested deferred row unavailable");
    require(resolve_code_lens(s,deferred[1])==eager[1],"nested deferred result differs from eager");
    auto& root=s.provider_facts["documents"][uri]["symbols"][0];
    auto& deeper=root["children"][1];
    auto& child=deeper["children"][0];
    root["version"]=3;root["uri"]=uri;
    child["version"]=3;child["uri"]=alias;
    require(code_lenses(s,params)==deferred && resolve_code_lens(s,deferred[1])==eager[1],"current nested binding lost");
    auto second_missing=[&](){
        auto current=code_lenses(s,params);
        require(current.size()==1&&current[0]==deferred[0],"invalid nested lens retained or independent sibling lost");
        bool unavailable=false;
        try{(void)resolve_code_lens(s,deferred[1]);}catch(const RpcFault& e){unavailable=e.code==-32602;}
        require(unavailable,"invalid nested lens resolved");
    };
    child["version"]=2;second_missing();child["version"]=3;
    child["version"]=3.0;second_missing();child["version"]=3;
    child["uri"]=other;second_missing();child["uri"]=uri;
    deeper["version"]=2;second_missing();deeper.erase("version");
    deeper["uri"]=other;second_missing();deeper.erase("uri");
    root["version"]=2;
    require(code_lenses(s,params).empty(),"invalid root offered lenses");
    root.erase("version");root.erase("uri");child.erase("version");child.erase("uri");
    require(code_lenses(s,params)==deferred&&resolve_code_lens(s,deferred[1])==eager[1],"legacy nested binding lost");
    // An explicit reference's version belongs to its own destination
    // document. Filter before identical-location deduplication.
    const string closed="file:///unopened.cpp";
    s.documents[other]={{"uri",other},{"version",4},{"text","abcdefghijk"}};
    child["references"]=Json::array({
        {{"uri",uri},{"range",use},{"version",2}},
        {{"uri",alias},{"range",use},{"version",3}},
        {{"uri",uri},{"range",last},{"version",3.0}},
        {{"uri",other},{"range",use},{"version",3}},
        {{"uri",other},{"range",use},{"version",4}},
        {{"uri",closed},{"range",use},{"version",7}},
        {{"uri",closed},{"range",last}}
    });
    auto resolved=resolve_code_lens(s,deferred[1]);
    require(resolved["command"]["title"]=="3 references","explicit current destination versions not retained");
    const auto refs=resolved["command"]["arguments"][2];
    require(refs==Json::array({
        {{"uri",uri},{"range",use},{"version",3}},
        {{"uri",other},{"range",use},{"version",4}},
        {{"uri",closed},{"range",last}}
    }),"stale or unbound versioned reference counted or masked current duplicate");
    s.documents[other]["version"]=5;
    resolved=resolve_code_lens(s,deferred[1]);
    require(resolved["command"]["title"]=="2 references","changed destination version not reflected");
    s.client_capabilities=Json::object();
    require(code_lenses(s,params)[1]==resolved,"eager/deferred reference filtering differs");

    Session fallback;
    fallback.snapshot=1; fallback.documents[uri]=document;
    local["text"] = document["text"];
    fallback.local_documents[uri]=local;
    auto local_eager=code_lenses(fallback,params);
    require(local_eager.size()==1,"current local source binding omitted");
    fallback.client_capabilities["experimental"]["cx"]["deferCodeLenses"]=true;
    auto local_deferred=code_lenses(fallback,params);
    require(resolve_code_lens(fallback,local_deferred[0])==local_eager[0],"current local resolve omitted");
    auto& bound = fallback.local_documents[uri];
    bound["text"]="different";
    require(code_lenses(fallback,params).empty(),"different local source reused");
    bool missing=false;
    try{(void)resolve_code_lens(fallback,local_deferred[0]);}catch(const RpcFault& e){missing=e.code==-32602;}
    require(missing,"different local source resolved");
    bound["text"]=document["text"];bound["sourceText"]="different";
    require(code_lenses(fallback,params).empty(),"different explicit sourceText reused");
    bound.erase("sourceText");bound["version"]=3.0;
    require(code_lenses(fallback,params).empty(),"floating local version reused");
    bound["version"]=3;bound.erase("text");
    require(code_lenses(fallback,params)==local_deferred,"legacy local source omitting text lost");

    // Local lexical references must identify an actual nonempty source span.
    bound["occurrences"].push_back({{"symbol",0},{"range",range(9,9)}});
    bound["occurrences"].push_back({{"symbol",0},{"range",range(9,20)}});
    bound["occurrences"].push_back({{"symbol",0},{"range",range(9,8)}});
    bound["occurrences"].push_back({{"symbol",0},{"range",{{"start",{{"line",1},{"character",0}}},{"end",{{"line",1},{"character",1}}}}}});
    require(code_lenses(fallback,params)==local_deferred,"valid local lens disappeared");
    auto filtered = resolve_code_lens(fallback,local_deferred[0]);
    require(filtered==local_eager[0],"invalid lexical reference range counted");
    require(prepare_code_lenses(document,bound)==local_eager,"direct local lexical count differed");
}
