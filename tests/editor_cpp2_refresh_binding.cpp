// SPDX-License-Identifier: Apache-2.0
#include "editor_project_refresh.hpp"
#include <cassert>
#include <fstream>
using namespace cx;using namespace cx::editor;
static void put(const Path& p,const string& text){std::ofstream f(p);f<<text;}
int main(int argc,char** argv){
 assert(argc==2);Session session;session.root=path(argv[1]);fs::create_directories(session.root);
 const auto generated=session.root/"main.cpp", original=session.root/"main.cpp2", unrelated=session.root/"other.cpp2";
 put(generated,"physical");put(original,"original");put(unrelated,"unrelated");
 const auto gen=document_file_uri(generated),orig=document_file_uri(original),other=document_file_uri(unrelated);
 session.documents={{gen,{{"text","physical"},{"version",2},{"languageId","cpp"}}},
                    {orig,{{"text","original"},{"version",3},{"languageId","cpp2"}}},
                    {other,{{"text","unsaved unrelated"},{"version",4},{"languageId","cpp2"}}}};
 auto query=[&](){return project_fact_bindings(session,gen,orig);};
 auto both=query(); assert(both.size()==2&&both.at(orig)==session.documents.at(orig)&&both.at(gen)==session.documents.at(gen));
 assert(project_fact_bindings(session,gen,"").size()==1);
 assert(project_fact_bindings(session,gen,gen).size()==1);
 session.documents[orig]["text"]="unsaved original";assert(query().size()==1);
 session.documents[orig]["text"]="original";session.documents[orig]["version"]="bad";assert(query().size()==1);
 session.documents[orig]["version"]=3;session.documents.erase(gen);assert(query().empty());
 session.documents[gen]=both.at(gen);session.documents[gen]["text"]="unsaved physical";
 bool stale=false;try{(void)query();}catch(const RpcFault& e){stale=e.code==-32802;} assert(stale);
}
