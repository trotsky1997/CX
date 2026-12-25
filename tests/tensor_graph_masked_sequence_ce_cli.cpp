// SPDX-License-Identifier: Apache-2.0
#include "tensor_graph_command.hpp"
#include <cassert>
#include <cmath>
#include <iostream>
using namespace cx;
void check(const Json& t,const char* id,Json shape,std::initializer_list<double> values) {
    assert(t["id"]==id && t["dtype"]=="f32" && t["shape"]==shape && t["values"].size()==values.size());
    std::size_t i=0;
    for(double v:values) assert(std::abs(t["values"][i++].get<double>()-v)<1e-6);
}
int main() {
    Options opts;opts.tensor_backend="cpu";
    const auto request=Json::parse(R"({
       "nodes":[{"id":"x","op":"input","shape":[2,2,2],"values":[0,0,0,0,0,0,0,0]},
                {"id":"score","op":"input","value":[[1,-1],[2,3]]},
                {"id":"m","op":"input","dtype":"u8","shape":[2,2],"values":[1,0,1,1]},
                {"id":"threshold","op":"constant","value":0},
                {"id":"generated","op":"gt","inputs":["score","threshold"]},
                {"id":"a","op":"masked_sequence_cross_entropy","inputs":["x","generated"],"labels":[0,999,1,99],"ignoredId":99},
                {"id":"b","op":"masked_sequence_cross_entropy","inputs":["x","m"],"labels":[0,999,1,99],"ignoredId":99},
                {"id":"loss","op":"add","inputs":["a","b"]}],
       "outputs":["a","b","loss","generated"],"gradients":{"loss":"loss","wrt":["x","score"]}})");
    auto r=tensor_graph_request(opts,request);
    check(r["outputs"][0],"a",Json::array(),{std::log(2.0)});
    check(r["outputs"][1],"b",Json::array(),{std::log(2.0)});
    check(r["outputs"][2],"loss",Json::array(),{2*std::log(2.0)});
    assert(r["outputs"][3]["id"]=="generated" && r["outputs"][3]["dtype"]=="u8" &&
        r["outputs"][3]["shape"]==Json::array({2,2}) && r["outputs"][3]["values"]==Json::array({1,0,1,1}));
    check(r["gradients"]["values"][0],"x",Json::array({2,2,2}),{-.5,.5,0,0,.5,-.5,0,0});
    check(r["gradients"]["values"][1],"score",Json::array({2,2}),{0,0,0,0});
    auto zero=request;
    zero["nodes"][1]["value"]=Json::array({Json::array({0,0}),Json::array({0,0})});
    zero["nodes"][2]["values"]=Json::array({0,0,0,0});
    zero["nodes"][5]["emptyPolicy"]="zero";zero["nodes"][6]["emptyPolicy"]="zero";
    auto z=tensor_graph_request(opts,zero);
    check(z["outputs"][0],"a",Json::array(),{0});
    check(z["outputs"][1],"b",Json::array(),{0});
    check(z["outputs"][2],"loss",Json::array(),{0});
    check(z["gradients"]["values"][0],"x",Json::array({2,2,2}),{0,0,0,0,0,0,0,0});
    const auto empty=Json::parse(R"({
       "nodes":[{"id":"x","op":"input","shape":[2,0,2],"values":[]},
                {"id":"m","op":"input","dtype":"u8","shape":[2,0],"values":[]},
                {"id":"loss","op":"masked_sequence_cross_entropy","inputs":["x","m"],"labels":[],"emptyPolicy":"zero"}],
       "outputs":["loss"],"gradients":{"loss":"loss","wrt":["x"]}})");
    auto e=tensor_graph_request(opts,empty);
    check(e["outputs"][0],"loss",Json::array(),{0});
    check(e["gradients"]["values"][0],"x",Json::array({2,0,2}),{});
    const auto nonfinite=Json::parse(R"({
       "nodes":[{"id":"n","op":"input","shape":[1,2,2],"values":[0,0,0,0]},
                {"id":"d","op":"constant","shape":[1,2,2],"values":[1,1,0,1]},
                {"id":"x","op":"div","inputs":["n","d"]},
                {"id":"m","op":"input","dtype":"u8","shape":[1,2],"values":[1,0]},
                {"id":"loss","op":"masked_sequence_cross_entropy","inputs":["x","m"],"labels":[0,999]}],
       "outputs":["loss"]})");
    auto reject=[&](const Options& opt,const Json& req,const char* code,const char* message) {
        bool caught=false;
        try {(void)tensor_graph_request(opt,req);}
        catch(const internal::Failure& e){
            if(e.code!=code || string(e.what())!=message)
                std::cerr<<"expected "<<code<<": "<<message<<"; got "<<e.code<<": "<<e.what()<<"\n";
            assert(e.code==code && string(e.what())==message);caught=true;
        }
        assert(caught);
    };
    auto bad=request;bad["nodes"][6].erase("labels");
    reject(opts,bad,"tensor-input","sequence labels must be a bounded array");
    bad=request;bad["nodes"][6]["labels"]=0;
    reject(opts,bad,"tensor-input","sequence labels must be a bounded array");
    for(const auto* field:{"labels","ignoredId"}) {
        for(auto value:{Json(-1),Json(1.5),Json(true),Json("2"),Json(nullptr),Json(1048577)}) {
            bad=request;
            if(string(field)=="labels")bad["nodes"][6][field][0]=value;
            else bad["nodes"][6][field]=value;
            reject(opts,bad,"tensor-input","expected a bounded nonnegative integer");
        }
    }
    bad=request;bad["nodes"][6]["labels"]=Json::array({0,1});
    reject(opts,bad,"tensor-graph","Sequence labels or mask shape differs");
    bad=request;bad["nodes"][2]["values"][1]=1;
    reject(opts,bad,"tensor-graph","Sequence label is outside classes");
    bad=request;bad["nodes"][2]["values"][1]=2;
    reject(opts,bad,"tensor-graph","Sequence mask requires zero or one");
    bad=request;bad["nodes"][2]["dtype"]="f32";
    reject(opts,bad,"tensor-graph","Sequence mask requires U8");
    bad=request;bad["nodes"][2]["shape"]=Json::array({4});
    reject(opts,bad,"tensor-graph","Sequence mask shape differs");
    bad=request;bad["nodes"][0]["shape"]=Json::array({4,2});
    reject(opts,bad,"tensor-graph","Sequence logits require [batch,time,classes]");
    bad=request;bad["nodes"][6]["inputs"]=Json::array({"x"});
    reject(opts,bad,"tensor-input","incorrect graph operation input count");
    for(auto value:{Json("ignore"),Json(false),Json(nullptr)}) {
        bad=request;bad["nodes"][6]["emptyPolicy"]=value;
        reject(opts,bad,"tensor-input","emptyPolicy must be error or zero");
    }
    for(const auto* field:{"axis","keepDims","epsilon","smoothing"}) {
        bad=request;bad["nodes"][6][field]=0;
        reject(opts,bad,"tensor-input","masked_sequence_cross_entropy uses the final class dimension without axis, keepDims, epsilon or smoothing");
    }
    bad=zero;bad["nodes"][5].erase("emptyPolicy");
    reject(opts,bad,"tensor-graph","Cross entropy has no active labels");
    bad=request;bad["gradients"]["wrt"]=Json::array({"generated"});
    reject(opts,bad,"tensor-graph","Gradients require f32 nodes");
    reject(opts,nonfinite,"tensor-graph","Cross entropy logits must be finite");
    Options ggml=opts;ggml.tensor_backend="ggml";
    bad=empty;bad["nodes"][1]["dtype"]="f32";
    reject(ggml,bad,"tensor-backend","masked_sequence_cross_entropy graph operation requires the CPU backend");
}
