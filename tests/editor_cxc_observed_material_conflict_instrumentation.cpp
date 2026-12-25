// SPDX-License-Identifier: Apache-2.0
#include "analyzer_project.hpp"
#include "editor_cxc_facts.hpp"
#include "editor_tsp_snapshot_query.hpp"
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <set>
#include <tuple>
#include <vector>
using namespace cx;using namespace cx::editor;
static void require(bool yes,const char* message){if(!yes)throw std::runtime_error(message);}
static string bytes(const Path& file){std::ifstream in(file,std::ios::binary);std::ostringstream out;out<<in.rdbuf();return out.str();}
int main(int argc,char** argv){
 require(argc==7,"primary, current header, sibling, old header text and two actual native reports required");
 const Path source=path(argv[1]),header=path(argv[2]),sibling=path(argv[3]),root=source.parent_path();
 const auto uri=document_file_uri(source),target=document_file_uri(header),independent=document_file_uri(sibling);
 const auto text=bytes(source),current_header=bytes(header),sibling_text=bytes(sibling),old_header=bytes(path(argv[4]));
 Json old_report,current_report;std::ifstream a(argv[5]),b(argv[6]);a>>old_report;b>>current_report;
 const Json docs={{uri,{{"text",text},{"version",7}}},{target,{{"text",current_header},{"version",8}}},
                  {independent,{{"text",sibling_text},{"version",9}}}};
 const auto records=analyzer_observed_inputs(root,current_report,root);
 Json current,primary,other;
 for(const auto& item:records){
   if(item.at("path")==u8(source))primary=item;
   if(item.at("path")==u8(header))current=item;
   if(item.at("path")==u8(sibling))other=item;
 }
 require(primary.at("text")==text&&current.at("text")==current_header&&other.at("text")==sibling_text,"real observed input material capture");
 auto old=current;old["text"]=old_header;
 auto unit=[&](const Json& report,Json header_materials){
   header_materials.push_back(primary);header_materials.push_back(other);
   return Json{{"status","collected"},{"source",u8(source)},{"sourceText",text},{"directory",u8(root)},
       {"inputMaterials",header_materials},{"report",report}};
 };
 const auto good=unit(current_report,Json::array({current,current}));
 const auto stale=unit(old_report,Json::array({old}));
 const auto bad=unit(old_report,Json::array({old,current}));
 const auto reversed=unit(current_report,Json::array({current,old,current}));
 for(const string state:{"current","stale","old_conflict","current_conflict","missing","sibling_unit","reversed_sibling_unit"}){
   Json units=Json::array({good});
   if(state=="stale")units=Json::array({stale});
   if(state=="old_conflict")units=Json::array({bad});
   if(state=="current_conflict")units=Json::array({reversed});
   if(state=="missing")units=Json::array({unit(current_report,Json::array())});
   if(state=="sibling_unit")units=Json::array({bad,good});
   if(state=="reversed_sibling_unit")units=Json::array({good,bad});
   const auto raw=cxc_type_facts(Json{{"format","cx-compile-facts/1"},{"units",units}},docs,9,root);
   const auto documents=normalize_facts(raw).at("documents");
   const bool present=state=="current"||state=="sibling_unit"||state=="reversed_sibling_unit";
   require(documents.contains(uri)&&documents.contains(independent)&&documents.contains(target)==present,"observed material bound incorrectly");
   auto expect=[&](const string& doc,const string& name,const string& type){
       bool seen=false;
       for(const auto& row:documents.at(doc).at("types")){
           if(!row.contains("cx")||!row.at("cx").contains("entity")||row.at("cx").at("entity").value("name",string{})!=name||
               row.at("cx").value("observationKind",string{})!="declaration")continue;
           require(row.at("declared").at("spelling")==type,"actual declared type mismatch");seen=true;
       }
       require(seen,"actual declaration missing");
   };
   expect(uri,"primary","int");expect(independent,"independent","int");
   if(present)expect(target,"observed","double");
   bool conflict=false;for(const auto& lim:raw.at("limitations"))if(lim.at("code")=="compile_observed_binding_conflict"){
       conflict=true;require(lim.at("uri")==target,"observed conflict URI");
   }
   require(conflict==(state=="old_conflict"||state=="current_conflict"||state=="sibling_unit"||state=="reversed_sibling_unit"),"observed material limitation");
   Session session;session.root=root;session.snapshot=9;session.documents=docs;
   session.provider_facts=normalize_facts(raw);session.facts=session.provider_facts;
   Json queries=Json::array();
   for(const auto& [doc,name,source_text,version,expected]:std::vector<std::tuple<string,string,string,int,string>>{
       {uri,"primary",text,7,"int"},{independent,"independent",sibling_text,9,"int"},{target,"observed",current_header,8,present?"double":""}}){
       const auto at=source_text.find(name);require(at!=string::npos,"exact native source range");
       const Json params={{"snapshot",9},{"textDocument",{{"uri",doc},{"version",version}}},
           {"range",{{"start",offset_position(source_text,at)},{"end",offset_position(source_text,at+name.size())}}}};
       for(bool native:{false,true}){
           session.native_tsp=native;
           auto actual=native_snapshot_query(session,params);
           if(expected.empty())require(actual.at("declaredType").is_null(),"unbound header cannot gain native type");
           else require(actual.at("status")=="ok"&&actual.at("declaredType").at("spelling")==expected,"actual unchanged/current declared view");
           if(name=="primary"&&(state=="sibling_unit"||state=="reversed_sibling_unit")){
               const auto& value=actual.at("declaredType");
               require(value.at("identityScope")=="fundamental-descriptor-agreement"&&!value.contains("reportTypeId")&&!value.contains("reportUnit")&&value.at("reportIdentities").size()==2,"descriptor only, retain two actual native provenance IDs");
               std::set<Json> expected_ids;
               for(const auto& row:documents.at(uri).at("types"))if(row.contains("cx")&&row.at("cx").contains("entity")&&row.at("cx").at("entity").value("name",string{})=="primary"&&row.at("cx").value("observationKind",string{})=="declaration"){
                   const auto& type=row.at("declared");expected_ids.insert(Json{{"reportUnit",type.at("reportUnit")},{"reportTypeId",type.at("reportTypeId")}});
               }
               require(expected_ids.size()==2,"actual reports use distinct report-local type identities");
               for(const auto& identity:value.at("reportIdentities"))require(expected_ids.count(identity)==1,"only actual reported identity evidence");
           }
           queries.push_back({{"name",name},{"nativeTsp",native},{"result",actual}});
       }
   }
   std::cout<<Json{{"queries",queries},{"state",state},{"inputMaterials",units[0].at("inputMaterials")},{"documents",documents},
       {"limitations",raw.at("limitations")}}.dump()<<'\n';
 }
}
