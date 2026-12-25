// SPDX-License-Identifier: Apache-2.0
#include "diagnostic.hpp"
#include <stdexcept>
using namespace cx;
void require(bool c,const char* m){if(!c)throw std::runtime_error(m);}
int main(){
    auto make=[](const char* unit,const string& excerpt,int column,int end){
        return Json{{"source","sample.cpp"},{"line",7},{"column",column},{"endColumn",end},
            {"columnUnit",unit},{"excerpt",excerpt},{"severity","error"},{"message","type mismatch"}};
    };
    // 'a' byte 1, e-acute bytes 2/3, 'x' byte 4. Display cells 1/2/3.
    const string text="a\xc3\xa9x";
    Json rows=Json::array({
        make("byte",text,3,4),       // invalid interior UTF-8 byte
        make("backend",text,4,5),    // unknown unit
        make("backend","\tx",2,3),  // unknown unit with tab
        make("byte",text,1,3),       // valid start, invalid byte end
        make("byte",text,2,4),       // valid mapped range
        make("display",text,3,4),    // explicit display coordinate
        make("backend","abcd",2,3)   // printable ASCII coincident
    });
    describe_locations(rows);
    const auto before=rows;
    const auto render=[&](int i){return render_diagnostics(Json::array({rows[i]}),false);};
    for(int i:{0,1,2}){
        require(!rows[i].contains("displayColumn"),"unexpected display mapping");
        const auto visible=render(i);
        require(visible.find("sample.cpp:7:"+std::to_string(rows[i].at("column").get<int>()))!=string::npos,"original header lost");
        require(visible.find("^")==string::npos,"unmapped byte/backend position displayed as caret");
    }
    require(rows[3].at("displayColumn")==1&&!rows[3].contains("endDisplayColumn"),"valid start invalid end fixture");
    require(render(3).find("^")!=string::npos&&render(3).find("~")==string::npos,"unmapped byte end extended highlight");
    require(rows[4].at("displayColumn")==2&&rows[4].at("endDisplayColumn")==3,"known byte mapping");
    for(int i:{4,5,6})require(render(i).find("^")!=string::npos,"known display or ASCII caret lost");
    require(rows==before,"render rewrote records");
}
