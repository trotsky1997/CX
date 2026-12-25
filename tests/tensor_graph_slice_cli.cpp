// SPDX-License-Identifier: Apache-2.0
#include "tensor_graph_command.hpp"
#include <cassert>
using namespace cx;
int main() {
    Options options;
    options.tensor_backend="cpu";
    const auto request=Json::parse(R"({
      "nodes":[{"id":"x","op":"input","value":[[1,2,3,4,5],[6,7,8,9,10]]},
               {"id":"s","op":"slice","axis":1,"start":1,"end":5,"stride":2,"inputs":["x"]},
               {"id":"first","op":"slice","axis":0,"start":0,"end":1,"inputs":["x"]},
               {"id":"empty","op":"slice","axis":1,"start":5,"end":5,"inputs":["x"]},
               {"id":"a","op":"sum","inputs":["s"]},
               {"id":"b","op":"sum","inputs":["first"]},
               {"id":"c","op":"sum","inputs":["empty"]},
               {"id":"ab","op":"add","inputs":["a","b"]},
               {"id":"loss","op":"add","inputs":["ab","c"]}],
      "outputs":["s","first","empty","loss"],
      "gradients":{"loss":"loss","wrt":["x"]}})");
    const auto result=tensor_graph_request(options,request);
    const auto& out=result["outputs"];
    assert(result["backend"]=="cpu");
    assert(out[0]["shape"]==Json::array({2,2}) && out[0]["values"]==Json::array({2,4,7,9}));
    assert(out[1]["shape"]==Json::array({1,5}) && out[1]["values"]==Json::array({1,2,3,4,5}));
    assert(out[2]["shape"]==Json::array({2,0}) && out[2]["values"]==Json::array());
    assert(out[3]["shape"]==Json::array() && out[3]["values"]==Json::array({37}));
    assert(result["gradients"]["values"][0]["shape"]==Json::array({2,5}));
    assert(result["gradients"]["values"][0]["values"]==Json::array({1,2,1,2,1,0,1,0,1,0}));
    const auto zero=Json::parse(R"({
      "nodes":[{"id":"x","op":"constant","shape":[0,5],"values":[]},
               {"id":"s","op":"slice","axis":1,"start":1,"end":5,"stride":2,"inputs":["x"]}],
      "outputs":["s"]})");
    const auto z=tensor_graph_request(options,zero);
    assert(z["outputs"][0]["shape"]==Json::array({0,2}) && z["outputs"][0]["values"]==Json::array());
    auto reject=[&](const Json &doc,const char *code,const char *message) {
        bool rejected=false;
        try {(void)tensor_graph_request(options,doc);}
        catch(const internal::Failure &e) {
            assert(e.code==code);assert(string(e.what())==message);rejected=true;
        }
        assert(rejected);
    };
    for(const char *key:{"axis","start","end"}) {
        auto invalid=request;invalid["nodes"][1].erase(key);
        reject(invalid,"tensor-input","slice requires axis, start and end");
    }
    auto bad=request;bad["nodes"][1]["stride"]=0;
    reject(bad,"tensor-graph","Graph slice step must be positive");
    bad=request;bad["nodes"][1]["end"]=0;
    reject(bad,"tensor-graph","Graph slice range is outside input");
    bad=request;bad["nodes"][1]["end"]=6;
    reject(bad,"tensor-graph","Graph slice range is outside input");
    bad=request;bad["nodes"][1]["axis"]=2;
    reject(bad,"tensor-graph","Graph slice requires a valid explicit axis");
    bad=request;bad["nodes"][1]["start"]=1.5;
    reject(bad,"tensor-input","expected a bounded nonnegative integer");
    bad=request;bad["nodes"][1]["stride"]=-1;
    reject(bad,"tensor-input","expected a bounded nonnegative integer");
}
