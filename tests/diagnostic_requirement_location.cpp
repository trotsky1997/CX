// SPDX-License-Identifier: Apache-2.0
#include "diagnostic.hpp"
#include <stdexcept>
using namespace cx;
void require(bool c,const char* m){if(!c)throw std::runtime_error(m);}
int main() {
    const Json first={{"role","failedRequirement"},{"source","concepts.hpp"},{"line",12},{"column",4},
        {"message","integral requirement evaluated to false"}};
    const Json second={{"role","failedRequirement"},{"source","constraints.hpp"},{"line",22},{"column",7},
        {"message","conversion requirement is invalid"}};
    const Json third={{"role","failedRequirement"},{"source","third.hpp"},{"line",32},{"column",2},
        {"message","third detail"}};
    const Json missing={{"role","failedRequirement"},{"message","unlocated detail"}};
    const Json row={{"severity","error"},{"code","CX4006"},{"source","main.cpp"},{"line",8},{"column",2},
        {"title","Constraints not satisfied"},{"failedRequirement","integral requirement evaluated to false"},
        {"related",Json::array({missing,first,second,third})}};
    const auto records=Json::array({row});
    const auto rendered=render_diagnostics(records,false);
    require(rendered.find("concepts.hpp:12:4  requirement failed here")!=string::npos,"primary requirement location omitted");
    require(rendered.find("constraints.hpp:22:7  requirement failed here")!=string::npos,"additional requirement location omitted");
    require(rendered.find("conversion requirement is invalid")!=string::npos,"additional explicit requirement text omitted");
    const auto primary=rendered.find("integral requirement evaluated to false");
    require(primary!=string::npos&&rendered.find("integral requirement evaluated to false",primary+1)==string::npos,"primary why duplicated");
    require(rendered.find("third.hpp")==string::npos&&rendered.find("unlocated detail")==string::npos,"bounded related location policy lost");
    require(records[0]==row,"raw report changed");
    auto ordinary=row; ordinary["code"]="compiler";
    const auto other=render_diagnostics(Json::array({ordinary}),false);
    require(other.find("requirement failed here")==string::npos,"generic diagnostic acquired constraint context");
}
