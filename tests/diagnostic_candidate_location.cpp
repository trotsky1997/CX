// SPDX-License-Identifier: Apache-2.0
#include "diagnostic.hpp"
#include <stdexcept>
using namespace cx;
void require(bool c,const char* m){if(!c)throw std::runtime_error(m);}
int main(){
    const Json first={{"role","candidate"},{"source","overloads.hpp"},{"line",10},{"column",3},{"message","candidate expects int"}};
    const Json second={{"role","candidate"},{"message","candidate expects Widget"}};
    const Json third={{"role","candidate"},{"source","hidden.hpp"},{"line",40},{"column",1},{"message","candidate expects long"}};
    const Json row={{"severity","error"},{"code","CX4005"},{"title","No matching function"},
        {"source","call.cpp"},{"line",4},{"column",6},{"related",Json::array({first,second,third})}};
    const auto records=Json::array({row});
    const auto rendered=render_diagnostics(records,false);
    require(rendered.find("overloads.hpp:10:3  candidate reported here")!=string::npos,"candidate source location omitted");
    require(rendered.find("candidate expects int")!=string::npos&&rendered.find("candidate expects Widget")!=string::npos,"candidate explanations lost");
    require(rendered.find("hidden.hpp")==string::npos&&rendered.find("candidate expects long")==string::npos,"existing related budget changed");
    require(records[0]==row,"raw diagnostic was modified");
    auto generic=row; generic["code"]="compiler";
    const auto ordinary=render_diagnostics(Json::array({generic}),false);
    require(ordinary.find("candidate reported here")==string::npos&&ordinary.find("candidate expects int")==string::npos,"generic diagnostic gained unrequested candidate context");
}
