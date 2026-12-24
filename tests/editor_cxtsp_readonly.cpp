// SPDX-License-Identifier: Apache-2.0
#include "../src/editor_cxtsp_readonly.hpp"
#include "../src/editor_tsp_snapshot_invalidation.hpp"
#include "../src/editor_type_occurrences.hpp"
#include "../src/editor_cxtsp.hpp"
#include <algorithm>
#include <cassert>

using namespace cx;
using namespace cx::editor;

int main() {
    Session publication;
    publication.root=fs::absolute(path("cxtsp-readonly-workspace"));
    publication.snapshot=42;
    publication.local_provider=true;
    publication.native_tsp=true;
    const string uri="file:///cxtsp-readonly-source.cpp";
    const string text="int value;";
    const Json range{{"start",{{"line",0},{"character",4}}},{"end",{{"line",0},{"character",4}}}};
    const Json type{{"kind","cx.native-type/1"},{"provider","cxc"},{"spelling","int"},
        {"origin","cxc.editor-facts.v1"},{"reportUnit","unit-A"},{"reportTypeId",7}};
    publication.provider_facts={{"snapshot",42},{"documents",{{uri,{{"version",3},{"sourceText",text},{"language","cpp"},
        {"types",Json::array({{{"range",range},{"computed",type}}})}}}}}};
    publication.facts=publication.provider_facts;
    publication.configuration={{"cxlsp",{{"target","local"},{"profile","debug"}}}};
    publication.initialized=true;
    publication.cancelled.insert("old");

    CxtspReadonlyFactory owner(publication);
    auto first=owner.connect(), second=owner.connect();
    assert(first.read_only_tsp && second.read_only_tsp);
    assert(!first.initialized && !second.initialized && first.cancelled.empty());
    assert(first.snapshot==42 && second.snapshot==42);
    assert(first.documents.at(uri).at("text")==text);
    assert(!first.type_handles && !second.type_handles);
    first.type_handles=std::make_shared<SnapshotHandleStore>(first);
    second.type_handles=std::make_shared<SnapshotHandleStore>(second);
    const Json query{{"snapshot",42},{"textDocument",{{"uri",uri},{"version",3}}},{"range",range}};
    const auto one=first.type_handles->acquire(query);
    const auto two=second.type_handles->acquire(query);
    assert(first.type_handles->belongs_to(first) && second.type_handles->belongs_to(second));
    assert(first.type_handles->get(one).at("computedType").at("spelling")=="int");
    assert(second.type_handles->get(two).at("computedType").at("spelling")=="int");
    assert(first.type_handles->release(one));
    assert(second.type_handles->get(two).at("computedType").at("spelling")=="int");

    assert(cxtsp_readonly_method("cx/typeSnapshot"));
    assert(cxtsp_readonly_method("typeServer/getSnapshot"));
    assert(cxtsp_readonly_method("cx/typeOccurrences"));
    assert(!cxtsp_readonly_method("cx/typeOccurrences/update"));
    assert(!cxtsp_readonly_method("cx/updateCxcFacts"));
    assert(!cxtsp_readonly_method("cx/updateFacts"));
    assert(!cxtsp_readonly_method("textDocument/didChange"));
    assert(!cxtsp_readonly_method("cx/loadProjectFacts"));
    assert(!cxtsp_readonly_method("cx/refreshProjectFacts"));
    assert(!cxtsp_readonly_method("cx/selectProjectContext"));

    const auto capabilities=cxtsp_capabilities(first);
    const auto& cx_capabilities=capabilities.at("experimental").at("cx");
    assert(cx_capabilities.at("readOnlySnapshot")==true);
    assert(cx_capabilities.at("snapshot")==42);
    const auto& methods=cx_capabilities.at("methods");
    assert(std::find(methods.begin(),methods.end(),Json("cx/typeOccurrences"))!=methods.end());
    for (const auto& method : methods) assert(cxtsp_readonly_method(method.get<string>()));
    for (const char* method : {"cx/updateCxcFacts","cx/updateFacts","cx/loadProjectFacts",
                               "cx/refreshProjectFacts","cx/selectProjectContext"}) {
        assert(std::find(methods.begin(),methods.end(),Json(method))==methods.end());
    }

    // The read-only publication retains explicit report-local occurrences.
    const Json occurrence_query{{"snapshot",42},{"reportUnit","unit-A"},{"reportTypeId",7}};
    const auto occurrences=native_type_occurrences(first,occurrence_query);
    assert(occurrences.at("total")==1);
    assert(occurrences.at("occurrences")[0].at("uri")==uri);
    assert(occurrences.at("occurrences")[0].at("range")==range);
    auto missing_query=occurrence_query;
    missing_query["reportUnit"]="unit-B";
    assert(native_type_occurrences(first,missing_query).at("occurrences").empty());
    auto stale_query=occurrence_query;
    stale_query["snapshot"]=41;
    bool stale=false;
    try { (void)native_type_occurrences(first,stale_query); }
    catch (const RpcFault& fault) { stale=fault.code==-32802; }
    assert(stale && first.snapshot==42 && second.snapshot==42);

    publication.provider_facts.clear();
    publication.snapshot=99;
    auto later=owner.connect();
    assert(later.snapshot==42 && later.documents.at(uri).at("text")==text);
    first.documents.at(uri)["text"]="changed";
    assert(second.documents.at(uri).at("text")==text);
    return 0;
}
