// SPDX-License-Identifier: Apache-2.0
#include "tensor_graph_command.hpp"
#include <cassert>
#include <cmath>
#include <iostream>
using namespace cx;
void check(const Json& t,const char* id,Json shape,std::initializer_list<double> values) {
    assert(t["id"]==id && t["dtype"]=="f32" && t["shape"]==shape && t["values"].size()==values.size());
    std::size_t i=0;
    for(double v:values) assert(std::abs(t["values"][i++].get<double>()-v)<1e-4);
}
int main() {
    Options opts;opts.tensor_backend="cpu";
    const auto request=Json::parse(R"({
       "nodes":[{"id":"x","op":"input","shape":[2,3,2],"values":[0,0,0,0,0,0,0,0,0,0,0,0]},
                {"id":"ce","op":"label_smoothed_cross_entropy","inputs":["x"],"axis":1,
                 "targets":[0,2,null,99],"ignoredId":99,"smoothing":0.25},
                {"id":"zero","op":"label_smoothed_cross_entropy","inputs":["x"],"axis":1,
                 "targets":[null,null,99,99],"ignoredId":99,"emptyPolicy":"zero"},
                {"id":"s","op":"constant","value":2},
                {"id":"w","op":"mul","inputs":["ce","s"]},
                {"id":"loss","op":"add","inputs":["w","zero"]}],
       "outputs":["ce","zero","loss"],"gradients":{"loss":"loss","wrt":["x"]}})");
    auto r=tensor_graph_request(opts,request);
    check(r["outputs"][0],"ce",Json::array(),{std::log(3.0)});
    check(r["outputs"][1],"zero",Json::array(),{0});
    check(r["outputs"][2],"loss",Json::array(),{2*std::log(3.0)});
    check(r["gradients"]["values"][0],"x",Json::array({2,3,2}),{-.5,.25,.25,.25,.25,-.5,0,0,0,0,0,0});
    const auto extreme=Json::parse(R"({
       "nodes":[{"id":"x","op":"input","value":[[1000,-1000]]},
                {"id":"ce","op":"label_smoothed_cross_entropy","inputs":["x"],"targets":[0]},
                {"id":"wrong","op":"label_smoothed_cross_entropy","inputs":["x"],"targets":[1],"emptyPolicy":"error"},
                {"id":"s","op":"constant","value":2},
                {"id":"loss","op":"mul","inputs":["wrong","s"]}],
       "outputs":["ce","wrong","loss"],"gradients":{"loss":"loss","wrt":["x"]}})");
    auto e=tensor_graph_request(opts,extreme);
    check(e["outputs"][0],"ce",Json::array(),{0});
    check(e["outputs"][1],"wrong",Json::array(),{2000});
    check(e["outputs"][2],"loss",Json::array(),{4000});
    check(e["gradients"]["values"][0],"x",Json::array({1,2}),{2,-2});
    const auto excluded_nonfinite=Json::parse(R"({
       "nodes":[{"id":"n","op":"input","value":[[0,0],[0,0]]},
                {"id":"d","op":"constant","value":[[1,1],[0,1]]},
                {"id":"x","op":"div","inputs":["n","d"]},
                {"id":"loss","op":"label_smoothed_cross_entropy","inputs":["x"],"targets":[0,null]}],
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
    auto bad=request;bad["nodes"][1].erase("targets");
    reject(opts,bad,"tensor-input","cross entropy targets must be a bounded array");
    bad=request;bad["nodes"][1]["targets"]=1;
    reject(opts,bad,"tensor-input","cross entropy targets must be a bounded array");
    bad=request;bad["nodes"][1]["targets"]=Json::array({0,2});
    reject(opts,bad,"tensor-graph","Cross entropy requires one target per row");
    for(const auto& value:{Json(-1),Json(1.5),Json(true),Json("2"),Json(1048577)}) {
        bad=request;bad["nodes"][1]["targets"][0]=value;
        reject(opts,bad,"tensor-input","expected a bounded nonnegative integer");
    }
    for(const auto& value:{Json(-1),Json(1.5),Json(true),Json("2"),Json(nullptr),Json(1048577)}) {
        bad=request;bad["nodes"][1]["ignoredId"]=value;
        reject(opts,bad,"tensor-input","expected a bounded nonnegative integer");
    }
    bad=request;bad["nodes"][1]["targets"][0]=3;
    reject(opts,bad,"tensor-graph","Cross entropy target is outside classes");
    bad=request;bad["nodes"][1]["axis"]=3;
    reject(opts,bad,"tensor-graph","Invalid cross entropy class axis");
    bad=request;bad["nodes"][1]["targets"]=Json::array({nullptr,nullptr,99,99});
    reject(opts,bad,"tensor-graph","Cross entropy has no active targets");
    for(const auto& value:{Json(-.1),Json(1.1),Json("0.2"),Json(true),Json(nullptr),Json(-1e-100),Json(1.000000001)}) {
        bad=request;bad["nodes"][1]["smoothing"]=value;
        reject(opts,bad,"tensor-input","smoothing must be a number in [0,1]");
    }
    for(const auto& value:{Json("ignore"),Json(false),Json(nullptr)}) {
        bad=request;bad["nodes"][1]["emptyPolicy"]=value;
        reject(opts,bad,"tensor-input","emptyPolicy must be error or zero");
    }
    for(const auto* option:{"keepDims","epsilon"}) {
        bad=request;bad["nodes"][1][option]=0;
        reject(opts,bad,"tensor-input","label_smoothed_cross_entropy returns scalar loss without keepDims or epsilon");
    }
    bad=request;bad["nodes"][1]["inputs"]=Json::array({"x","x"});
    reject(opts,bad,"tensor-input","incorrect graph operation input count");
    bad=request;bad["nodes"][0]["dtype"]="u8";
    reject(opts,bad,"tensor-graph","Graph operations require f32");
    reject(opts,excluded_nonfinite,"tensor-graph","Cross entropy logits must be finite");
    Options ggml=opts;ggml.tensor_backend="ggml";
    reject(ggml,request,"tensor-backend","label_smoothed_cross_entropy graph operation requires the CPU backend");
}
