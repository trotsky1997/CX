// SPDX-License-Identifier: Apache-2.0
#include "diagnostic.hpp"
#include <stdexcept>
using namespace cx;
void require(bool c,const char* m){if(!c)throw std::runtime_error(m);}
int main(){
    const Json first={{"role","instantiation"},{"source","main.cpp"},{"line",8},{"column",2},{"message","in instantiation of first requested here"}};
    const Json frame={{"role","instantiation"},{"source","adapter.hpp"},{"line",12},{"column",3},{"message","required from adapter"}};
    const Json second={{"role","instantiation"},{"source","wrapper.hpp"},{"line",20},{"column",4},{"message","required from wrapper"}};
    const Json third={{"role","instantiation"},{"source","extra.hpp"},{"line",30},{"column",5},{"message","required from extra"}};
    const Json row={{"severity","error"},{"code","CX4004"},{"title","Expected int, got Widget"},{"source","main.cpp"},
        {"line",8},{"column",2},{"primaryRole","instantiation"},{"related",Json::array({first,frame,second,third})}};
    const Json records=Json::array({row});
    const auto rendered=render_diagnostics(records,false);
    require(rendered.find("main.cpp:8:2  instantiated here")!=string::npos,"instantiation primary label missing");
    require(rendered.find("adapter.hpp:12:3  required from adapter")!=string::npos &&
            rendered.find("wrapper.hpp:20:4  required from wrapper")!=string::npos,"related instantiation context missing");
    require(rendered.find("first requested here")==string::npos && rendered.find("extra.hpp")==string::npos,"duplicate primary or excess frame displayed");
    require(records[0]==row,"original diagnostic changed");
    auto normal=row;
    normal.erase("primaryRole");
    normal["related"]=Json::array({frame});
    const auto ordinary=render_diagnostics(Json::array({normal}),false);
    require(ordinary.find("instantiated here")==string::npos&&ordinary.find("required from adapter")!=string::npos,"ordinary primary mislabeled or trace missing");
}
