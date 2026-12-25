// SPDX-License-Identifier: Apache-2.0
#include "diagnostic.hpp"
#include <stdexcept>
using namespace cx;
void require(bool c,const char* m){if(!c)throw std::runtime_error(m);}
int main(){
    // Existing CX4007 review-only action shape from diagnostic_rules.cpp;
    // this is a renderer contract fixture, not a compiler-produced record.
    const Json review={{"title","Transfer ownership to the container"},{"applicability","review"},
        {"requires",Json::array({"ownership transfer is intended","the original value is no longer needed"})}};
    const Json display={{"severity","error"},{"code","CX4007"},{"title","push_back would copy a std::unique_ptr"},
        {"message","original compiler message"},{"actions",Json::array({
            {{"title","ordinary nonreview action"}},review,{{"title","later action"},{"applicability","review"}}
        })},{"suggestions",Json::array({"Existing help"})}};
    const Json records=Json::array({display});
    const auto human=render_diagnostics(records,false);
    require(human.find("review")!=string::npos&&human.find("Transfer ownership to the container")!=string::npos,"explicit review-only action hidden");
    require(human.find("ownership transfer is intended")!=string::npos&&human.find("the original value is no longer needed")!=string::npos,"explicit conditions hidden");
    require(human.find("ordinary nonreview action")==string::npos&&human.find("later action")==string::npos,"unselected actions displayed");
    require(human.find("Existing help")!=string::npos&&records[0]==display&&!review.contains("edits"),"existing help or original record changed");
    auto edit=display;
    edit["actions"]=Json::array({{{"title","Existing edit review"},{"edits",Json::array({{{"replacement","x"}}})}}});
    const auto old=render_diagnostics(Json::array({edit}),false);
    require(old.find("Existing edit review")!=string::npos,"existing edit review hidden");
    auto no_review=display;
    no_review["actions"]=Json::array({{{"title","ordinary nonreview action"}}});
    require(render_diagnostics(Json::array({no_review}),false).find("ordinary nonreview action")==string::npos,"nonreview action gained review");
}
