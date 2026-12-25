// SPDX-License-Identifier: Apache-2.0
#include "tensor_graph_command.hpp"
#include <cassert>
using namespace cx;
int main() {
    Options options;
    options.tensor_backend="cpu";
    const auto request=Json::parse(R"({
      "nodes":[{"id":"base","op":"input","value":[[1,2,3,4,5],[6,7,8,9,10]]},
               {"id":"values","op":"input","value":[[100,200],[300,400]]},
               {"id":"empty","op":"input","shape":[2,0],"values":[]},
               {"id":"out","op":"slice_assign","axis":1,"start":1,"end":5,"stride":2,"inputs":["base","values"]},
               {"id":"same","op":"slice_assign","axis":1,"start":5,"end":5,"inputs":["base","empty"]},
               {"id":"seed","op":"constant","shape":[2,5],"values":[1,2,3,4,5,6,7,8,9,10]},
               {"id":"weighted","op":"mul","inputs":["out","seed"]},
               {"id":"loss","op":"sum","inputs":["weighted"]}],
      "outputs":["out","same","base","loss"],"gradients":{"loss":"loss","wrt":["base","values","empty"]}})");
    const auto result=tensor_graph_request(options,request);
    assert(result["format"]=="cx-tensor-result/1" && result["backend"]=="cpu");
    const auto& out=result["outputs"];
    assert(out[0]["shape"]==Json::array({2,5}) && out[0]["values"]==Json::array({1,100,3,200,5,6,300,8,400,10}));
    assert(out[1]["values"]==Json::array({1,2,3,4,5,6,7,8,9,10}));
    assert(out[2]["values"]==out[1]["values"]);
    assert(out[3]["shape"]==Json::array() && out[3]["values"]==Json::array({6935}));
    const auto& grad=result["gradients"]["values"];
    assert(grad[0]["shape"]==Json::array({2,5}) && grad[0]["values"]==Json::array({1,0,3,0,5,6,0,8,0,10}));
    assert(grad[1]["shape"]==Json::array({2,2}) && grad[1]["values"]==Json::array({2,4,7,9}));
    assert(grad[2]["shape"]==Json::array({2,0}) && grad[2]["values"]==Json::array());

    const auto alias=Json::parse(R"({
      "nodes":[{"id":"x","op":"input","value":[1,2,3]},
               {"id":"y","op":"slice_assign","axis":0,"start":0,"end":3,"inputs":["x","x"]},
               {"id":"loss","op":"sum","inputs":["y"]}],
      "outputs":["y"],"gradients":{"loss":"loss","wrt":["x"]}})");
    const auto same=tensor_graph_request(options,alias);
    assert(same["outputs"][0]["values"]==Json::array({1,2,3}));
    assert(same["gradients"]["values"][0]["values"]==Json::array({1,1,1}));

    auto reject=[&](const Json& req,const char* code,const char* msg){
        bool caught=false;
        try {(void)tensor_graph_request(options,req);}
        catch(const internal::Failure& error){assert(error.code==code && string(error.what())==msg);caught=true;}
        assert(caught);
    };
    for(const auto* field:{"axis","start","end"}) {
        auto bad=request;bad["nodes"][3].erase(field);
        reject(bad,"tensor-input","slice_assign requires axis, start and end");
    }
    for(const auto* field:{"axis","start","end","stride"}) {
        auto bad=request;bad["nodes"][3][field]=-1;
        reject(bad,"tensor-input","expected a bounded nonnegative integer");
    }
    auto bad=request;bad["nodes"][3]["stride"]=1.5;
    reject(bad,"tensor-input","expected a bounded nonnegative integer");
    bad=request;bad["nodes"][3]["end"]=1048577;
    reject(bad,"tensor-input","expected a bounded nonnegative integer");
    bad=request;bad["nodes"][3]["axis"]=2;
    reject(bad,"tensor-graph","Graph slice_assign requires a valid explicit axis");
    bad=request;bad["nodes"][3]["stride"]=0;
    reject(bad,"tensor-graph","Graph slice_assign step must be positive");
    bad=request;bad["nodes"][3]["end"]=6;
    reject(bad,"tensor-graph","Graph slice_assign range is outside input");
    bad=request;bad["nodes"][3]["start"]=4;bad["nodes"][3]["end"]=2;
    reject(bad,"tensor-graph","Graph slice_assign range is outside input");
    bad=request;bad["nodes"][3]["stride"]=1;
    reject(bad,"tensor-graph","Graph slice_assign values shape differs");
    bad=request;bad["nodes"][3]["inputs"]=Json::array({"base"});
    reject(bad,"tensor-input","incorrect graph operation input count");
}
