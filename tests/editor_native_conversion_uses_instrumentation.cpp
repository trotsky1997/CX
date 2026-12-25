// SPDX-License-Identifier: Apache-2.0
#include "editor_native_type_uses.hpp"
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <set>
using namespace cx;using namespace cx::editor;
static void require(bool ok,const char* msg){if(!ok)throw std::runtime_error(msg);}
int main(int argc,char** argv){
 require(argc==4,"actual source and two native CXC reports required");
 const Path source=path(argv[1]);const auto uri=document_file_uri(source);
 std::ifstream input(source);std::ostringstream buf;buf<<input.rdbuf();const auto text=buf.str();
 Json units=Json::array();std::vector<std::set<Json>> ids;
 for(int i=2;i<4;++i){
   Json raw;std::ifstream in(argv[i]);in>>raw;require(raw.at("unit")==u8(source),"actual report source");
   std::set<Json> endpoints;std::set<string> kinds;
   for(const auto& row:raw.at("observations"))if(row.contains("conversion")){
     require(row.at("file")==u8(source)&&row.at("extent")=="byte-range","actual raw observation range");
     const auto& range=row.at("range");auto begin=range.at("beginByte").get<size_t>(),end=range.at("endByte").get<size_t>();
     require(range.at("file")==u8(source)&&end>=begin&&text.substr(begin,end-begin)=="value","independent actual token");
     size_t offset=0;for(int line=1;line<row.at("line").get<int>();++line)offset=text.find('\n',offset)+1;
     require(offset+row.at("column").get<size_t>()-1==begin,"exact producer point");
     const auto& conversion=row.at("conversion");
     require(!conversion.contains("source")&&conversion.at("destination").is_number_integer(),"explicit destination only");
     endpoints.insert(conversion.at("destination"));kinds.insert(conversion.at("kind").get<string>());
   }
   require(endpoints.size()==3&&kinds.contains("float-to-int-domain")&&kinds.contains("float-width-reduction"),"actual three destinations");
   require(kinds.contains("integer-range-exclusion")== (i==2),"actual distinct compiler contexts");
   ids.push_back(endpoints);
   units.push_back({{"status","collected"},{"source",u8(source)},{"directory",u8(source.parent_path())},{"sourceText",text},{"report",raw}});
 }
 Session s;s.root=source.parent_path();s.snapshot=7;s.documents={{uri,{{"version",1},{"text",text}}}};
 s.analyzer_materials=Json::array({{{"snapshot",7},{"directory",u8(s.root)},{"documents",s.documents},
    {"report",{{"format","cx-compile-facts/1"},{"units",units}}}}});
 for(size_t index=0;index<units.size();++index){
   const auto& raw=units.at(index).at("report");const auto& rows=raw.at("observations");
   for(const auto& id:ids.at(index)){
     Json q={{"snapshot",7},{"compilerMaterial",0},{"compileUnit",index},{"typeId",id}};
     const auto plain=native_type_uses(s,q);q["includeConversionDestinations"]=false;
     require(native_type_uses(s,q)==plain,"unchanged explicit false");q["includeConversionDestinations"]=true;
     const auto actual=native_type_uses(s,q);Json expected=plain.at("matches");
     for(size_t r=0;r<rows.size();++r)if(rows[r].contains("conversion")&&rows[r]["conversion"]["destination"]==id)
         expected.push_back({{"table","observations"},{"rowIndex",r},{"record",rows[r]},{"field","conversion.destination"},{"typeId",id}});
     require(expected.size()==plain.at("matches").size()+1&&actual["matches"]==expected&&actual["total"]==expected.size(),"exact actual raw record and unchanged prior ordering");
     require(actual["compileUnit"]==index&&actual["reportUnit"]==u8(source),"exact selected material context");
     q["maxResults"]=0;const auto bounded=native_type_uses(s,q);require(bounded["total"]==actual["total"]&&bounded["matches"].empty(),"bounded count");
     std::cout<<Json{{"params",q},{"plain",plain},{"actual",actual},{"bounded",bounded}}.dump()<<'\n';
   }
 }
 s.analyzer_materials[0]["report"]["units"][1]["sourceText"]="obsolete";
 bool stale=false;try{(void)native_type_uses(s,{{"snapshot",7},{"compilerMaterial",0},{"compileUnit",1},{"typeId",*ids[1].begin()},{"includeConversionDestinations",true}});}catch(const RpcFault& e){stale=e.code==-32802;}
 require(stale,"stale selected source refusal");std::cout<<Json{{"staleRefused",stale}}.dump()<<'\n';
}
