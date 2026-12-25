// SPDX-License-Identifier: Apache-2.0
#include "editor_cxc_facts.hpp"
#include "editor_native_constraint_query.hpp"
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
 Json raw;std::ifstream report(argv[2]);report>>raw;
 const auto& stage=raw.at("scopeLookups");require(stage.at("status")=="computed"&&stage.at("device")=="cpu","actual CPU lookup stage");
 Session s;s.root=source.parent_path();s.snapshot=7;s.documents={{uri,{{"version",1},{"text",text}}}};
 s.provider_facts=normalize_facts(cxc_type_facts(raw,s.documents,7,s.root));
 std::set<string> states;
 for(const auto& row:stage.at("rows")){
   require(row.at("extent")=="point"&&path(row.at("file").get<string>())==source,"genuine source point");
   size_t offset=0;for(int line=1;line<row.at("line").get<int>();++line)offset=text.find('\n',offset)+1;
   offset+=row.at("column").get<size_t>()-1;
   require(text.substr(offset,row.at("name").get<string>().size())==row.at("name").get<string>(),"independent source token");
   Json params={{"snapshot",7},{"textDocument",{{"uri",uri},{"version",1}}},{"position",offset_position(text,offset)}};
   const auto result=native_context_query(s,params);bool found=false;
   for(const auto& item:result.at("contexts"))if(item.contains("scopeLookupContext")){
     const auto& lookup=item.at("scopeLookupContext");
     if(lookup.at("record")!=row)continue;
     found=true;require(item.at("typeId").is_null()&&item.at("range").at("start")==params.at("position")&&
                     item.at("range").at("end")==params.at("position")&&lookup.at("reportUnit")==u8(source)&&
                     lookup.at("requested")==stage.at("requested")&&lookup.at("device")==stage.at("device"),"exact point/producer provenance");
   }
   require(found&&result.at("satisfiability")=="unavailable","actual raw scope lookup context missing");
   params["typeRole"]="declared";const auto typed=native_context_query(s,params);for(const auto& item:typed.at("contexts"))require(!item.contains("scopeLookupContext"),"point context not a type role");
   states.insert(row.at("state").get<string>());
   std::cout<<Json{{"raw",row},{"result",result},{"typed",typed}}.dump()<<'\n';
 }
 require(states.contains("found")&&states.contains("unsupported"),"actual ordinary supported and unsupported lookup evidence");
}
