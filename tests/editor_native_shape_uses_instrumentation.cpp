// SPDX-License-Identifier: Apache-2.0
#include "editor_native_type_uses.hpp"
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <set>
using namespace cx;using namespace cx::editor;
static void require(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
int main(int argc,char** argv){
 require(argc==3,"actual CXC source and report required");
 const Path source=path(argv[1]);const auto uri=document_file_uri(source);
 std::ifstream in(source);std::ostringstream buffer;buffer<<in.rdbuf();const auto text=buffer.str();
 Json report;std::ifstream facts(argv[2]);facts>>report;
 const auto& shape=report.at("typeShapeQueries");require(shape.at("status")=="computed"&&shape.at("device")=="cpu","actual CPU shape stage");
 const auto& rows=shape.at("rows");require(!rows.empty(),"genuine shape rows required");
 std::set<Json> ids;for(const auto& row:rows){
   require(row.at("extent")=="point"&&!row.contains("range"),"actual producer point, no guessed range");
   require(path(row.at("file").get<string>())==source,"actual source identity");
   bool observed=false;for(const auto& obs:report.at("observations"))
      if(obs.value("file",string{})==u8(source)&&obs.at("line")==row.at("line")&&obs.at("column")==row.at("column"))
         observed=true;
   require(observed,"shape relation point belongs to an actual source observation");
   ids.insert(row.at("sourceTypeId"));ids.insert(row.at("targetTypeId"));
 }
 Session s;s.root=source.parent_path();s.snapshot=7;s.documents={{uri,{{"version",1},{"text",text}}}};
 Json unit={{"status","collected"},{"source",u8(source)},{"directory",u8(s.root)},{"sourceText",text},{"report",report}};
 s.analyzer_materials=Json::array({{{"snapshot",7},{"directory",u8(s.root)},{"documents",s.documents},
    {"report",{{"format","cx-compile-facts/1"},{"units",Json::array({unit})}}}}});
 for(const auto& id:ids){
   Json params={{"snapshot",7},{"compilerMaterial",0},{"compileUnit",0},{"typeId",id}};
   const auto plain=native_type_uses(s,params);params["includeShapeQueries"]=true;
   const auto actual=native_type_uses(s,params);
   const auto& coverage=actual.at("shapeQueryCoverage");
   require(coverage.at("status")==shape.at("status")&&coverage.at("requested")==shape.at("requested")&&coverage.at("device")==shape.at("device")&&!coverage.at("compatibilityInferred").get<bool>(),"actual stage provenance");
   Json expected=Json::array();for(size_t r=0;r<rows.size();++r)for(const char* field:{"sourceTypeId","targetTypeId"})
      if(rows[r].at(field)==id)expected.push_back({{"table","typeShapeQueries.rows"},{"rowIndex",r},{"record",rows[r]},{"field",field},{"typeId",id}});
   Json found=Json::array();for(const auto& match:actual.at("matches"))
      if(match.at("table")=="typeShapeQueries.rows")found.push_back(match);
   require(found==expected&&actual.at("total").get<size_t>()==plain.at("total").get<size_t>()+expected.size(),"exact raw endpoint uses and prior counts");
   require(actual.at("compileUnit")==0&&actual.at("reportUnit")==u8(source),"report-local scope");
   auto bounded=params;bounded["maxResults"]=0;const auto count=native_type_uses(s,bounded);
   require(count.at("total")==actual.at("total")&&count.at("matches").empty(),"bounded raw uses");
   std::cout<<Json{{"params",params},{"plain",plain},{"actual",actual},{"count",count}}.dump()<<'\n';
 }
 s.analyzer_materials[0]["report"]["units"][0]["sourceText"]="obsolete";
 bool stale=false;try{(void)native_type_uses(s,{{"snapshot",7},{"compilerMaterial",0},{"compileUnit",0},{"typeId",*ids.begin()},{"includeShapeQueries",true}});}catch(const RpcFault& e){stale=e.code==-32802;}require(stale,"actual report stale primary must refuse");
 std::cout<<Json{{"state","stale-primary"},{"refused",stale}}.dump()<<'\n';
}
