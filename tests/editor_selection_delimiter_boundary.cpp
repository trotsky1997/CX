// SPDX-License-Identifier: Apache-2.0
#include "editor_selection_ranges.hpp"
#include <stdexcept>
using namespace cx;
using namespace cx::editor;
void require(bool c,const char* m){if(!c)throw std::runtime_error(m);}
Json pos(int character){return {{"line",0},{"character",character}};}
Json range(int b,int e){return {{"start",pos(b)},{"end",pos(e)}};}
Json chain(const string& source,int cursor){
    const auto result=selection_ranges(source,Json::array({pos(cursor)}));
    require(result.size()==1,"one selection");
    Json spans=Json::array();const Json* next=&result[0];
    while(next){spans.push_back(next->at("range"));next=next->contains("parent")?&next->at("parent"):nullptr;}
    return spans;
}
int main(){
    require(chain("()()",2)==Json::array({range(2,2),range(2,4),range(0,4)}),"adjacent opener selected completed block");
    require(chain("{}{}",2)==Json::array({range(2,2),range(2,4),range(0,4)}),"adjacent brace opener selected completed block");
    require(chain("{()()}",3)==Json::array({range(3,3),range(3,5),range(0,6)}),"nested adjacent siblings not distinguished");
    require(chain("(x);",3)==Json::array({range(3,3),range(0,4)}),"closed group selected after delimiter");
    require(chain("(x);",1)==Json::array({range(1,2),range(0,3),range(0,4)}),"interior word/group selection changed");
    require(chain("f(x);",1)==Json::array({range(1,1),range(1,4),range(0,5)}),"call opener captured preceding identifier");
    require(chain("arr[i];",3)==Json::array({range(3,3),range(3,6),range(0,7)}),"subscript opener captured preceding identifier");
    require(chain("T{x};",1)==Json::array({range(1,1),range(1,4),range(0,5)}),"brace opener captured preceding identifier");
    require(chain("f(x);",0)==Json::array({range(0,1),range(0,5)}),"ordinary identifier selection changed");
    require(chain("f(",1)==Json::array({range(0,1),range(0,2)}),"unclosed group invented");
    require(chain("\"x(y)\"",2)==Json::array({range(1,2),range(0,6)}),"literal opener treated as a group");
    require(chain("f(alpha,beta);",3)==Json::array({range(2,7),range(2,12),range(1,13),range(0,14)}),
        "argument group content selection missing");
    require(chain("arr[a+b];",6)==Json::array({range(6,7),range(4,7),range(3,8),range(0,9)}),
        "subscript group content selection missing");
    require(chain("f(alpha,beta);",1)==Json::array({range(1,1),range(1,13),range(0,14)}),
        "opener selected invented interior");
    require(chain("ns::Type::member;",5)==Json::array({range(4,8),range(0,16),range(0,17)}),
        "qualified name selection missing");
    require(chain("ns::Type::member;",11)==Json::array({range(10,16),range(0,16),range(0,17)}),
        "qualified member selection missing");
    require(chain("\"ns::Type\";",6)==Json::array({range(5,9),range(0,10),range(0,11)}),
        "qualified name fabricated in literal");
    require(chain("ns:: Type;",6)==Json::array({range(5,9),range(0,10)}),
        "noncontiguous name incorrectly expanded");
    require(chain("auto x = 1.25e-3;",12)==Json::array({range(11,14),range(9,16),range(0,17)}),
        "exponent number token selection missing");
    require(chain("int x = 1'000;",11)==Json::array({range(10,13),range(8,13),range(0,14)}),
        "digit separator token selection missing");
    require(chain("auto x = 1+2;",12)==Json::array({range(11,12),range(0,13)}),
        "binary plus collapsed into numeric token");
}
