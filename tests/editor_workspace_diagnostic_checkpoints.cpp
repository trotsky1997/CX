// SPDX-License-Identifier: Apache-2.0
#include "editor_workspace_diagnostic_checkpoints_fixture.hpp"
using namespace workspace_progress_fixture;
int main(){
    for(string stage:{"before","begin","partial","report","none"}){
        auto s=session();const auto old=s.workspace_diagnostic_results;const auto facts=s.facts;
        const auto result=run(s,stage);const auto sequence=kinds(result);
        if(stage=="before"){
            require(result.at("error")==-32800&&sequence.empty(),"precancel emitted notification");
        }else{
            check_begin(result);
            if(stage=="begin")require(sequence==Json::array({"begin","end"}),"begin cancellation did work");
            if(stage=="partial")require(sequence==Json::array({"begin","partial","end"}),"post-cancel report emitted");
            if(stage=="report")require(sequence==Json::array({"begin","partial","report","end"}),"unexpected work after report cancellation");
        }
        if(stage=="none"){
            require(result.at("response")==Json{{"items",Json::array()}},"partial final reply mismatch");
            require(sequence==Json::array({"begin","partial","report","partial","report","partial","report","end"}),"bounded progress sequence mismatch");
            const auto& events=result.at("events");
            require(events[2]["params"]["value"]["percentage"]==40&&events[4]["params"]["value"]["percentage"]==80&&events[6]["params"]["value"]["percentage"]==100,"percentage sequence");
            require(s.workspace_diagnostic_results.size()==1&&s.workspace_diagnostic_results.contains("file:///workspace/live.cpp"),"cache did not commit");
        }else{
            require(result.at("error")==-32800&&s.workspace_diagnostic_results==old,"cancelled result cache committed");
            if(stage=="before"||stage=="begin")require(s.facts==facts,"provider diagnostic stage ran despite early cancellation");
        }
    }
}
